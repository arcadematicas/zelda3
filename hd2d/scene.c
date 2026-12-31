#include <math.h>
#include <string.h>
#include "src/types.h"
#include "src/variables.h"
#include "src/zelda_rtl.h"
#include "src/overworld.h"
#include "src/dungeon.h"
#include "src/assets.h"
#include "src/load_gfx.h"
#include "src/sprite.h"
#include "src/sprite_main.h"
#include "snes/ppu.h"
#include "hd2d/scene.h"
#include "hd2d/hd2d.h"
#include "hd2d/stage.h"
#include "src/ending.h"
#include "src/misc.h"
#include "snes/dma.h"
#include "hd2d/drama.h"
#include "hd2d/seamless.h"

// ---------------------------------------------------------------- entities --
#include "src/player.h"
#include "src/ancilla.h"
#define ether_x2 (*(uint16*)(g_ram+0x1580E))  // these as in ancilla.c
#define swordbeam_x (*(uint16*)(g_ram+0x1580E))
#define swordbeam_y (*(uint16*)(g_ram+0x15810))
#define bombos_fire_step ((uint8*)(g_ram+0x15810))
#define turtlerock_ctr (some_menu_ctr)
  // as in overworld.c
typedef struct Owner { uint8 kind, index; } Owner;
static Owner g_owner[128];
static OamEnt g_oam_before[128];
static bool g_in_story;  // the capture of the story before the title is under way
static uint8 attract_sequence_kept, attract_state_kept;
static int g_depth, g_cur_kind, g_cur_index;

void Hd2d_BeginFrame(void) {
  memset(g_owner, 0, sizeof(g_owner));
  g_depth = 0;
}

// Link below the magic cape: the game hides his pieces, here they are as they would be without it.
enum { kLinkPieces = 12 };
static OamEnt g_cape_oam[kLinkPieces];
static uint8 g_cape_ext[kLinkPieces];
static int g_cape_first = -1;

void Hd2d_KeepLink(int first) {
  g_cape_first = first;
  memcpy(g_cape_oam, &oam_buf[first], sizeof(g_cape_oam));
  memcpy(g_cape_ext, &bytewise_extended_oam[first], sizeof(g_cape_ext));
}

void Hd2d_BeginEntity(int owner, int index) {
  if (g_depth++ == 0) {
    if (owner == kHd2dOwner_Link) g_cape_first = -1;
    g_cur_kind = owner, g_cur_index = index;
    memcpy(g_oam_before, oam_buf, sizeof(g_oam_before));
  }
}

void Hd2d_EndEntity(void) {
  if (g_depth == 0 || --g_depth != 0)
    return;
  for (int i = 0; i < 128; i++) {
    if (memcmp(&g_oam_before[i], &oam_buf[i], sizeof(OamEnt)) != 0)
      g_owner[i] = (Owner){ g_cur_kind, g_cur_index };
  }
  for (int i = 0; i < kLinkPieces && g_cur_kind == kHd2dOwner_Link && g_cape_first >= 0; i++) g_owner[g_cape_first + i] = (Owner){ kHd2dOwner_Link, 0 };
}

// --------------------------------------------------------------------- map --
// The whole overworld, unpacked from the assets on demand. Used for the strip of
// neighbouring areas that the tilted camera can see beyond the loaded area.
static uint16 g_world[128][32 * 32];
static bool g_world_loaded[128];

static uint16 Map32Quarter(const uint8 *tab, int def) {
  const uint8 *ov = tab + (def >> 2) * 6;
  int i = def & 3;
  uint8 hi = ov[4 + (i >> 1)];
  return ov[i] | ((i & 1) ? hi & 0xf : hi >> 4) << 8;
}

static const uint16 *WorldScreen(int s) {
  if (!g_world_loaded[s]) {
    static uint8 hi[4096], lo[4096];
    Decompress_bank02(hi, kOverworld_Hibytes_Comp(s).ptr);
    Decompress_bank02(lo, kOverworld_Lobytes_Comp(s).ptr);
    for (int i = 0; i < 256; i++) {
      int def = hi[i] << 8 | lo[i];
      uint16 *d = &g_world[s][(i >> 4) * 64 + (i & 15) * 2];
      d[0] = Map32Quarter(kMap32ToMap16_0, def);
      d[1] = Map32Quarter(kMap32ToMap16_1, def);
      d[32] = Map32Quarter(kMap32ToMap16_2, def);
      d[33] = Map32Quarter(kMap32ToMap16_3, def);
    }
    g_world_loaded[s] = true;
  }
  return g_world[s];
}

// Big areas consist of four, the first one tells how all of them look.
static int HeadOf(int s) {
  static const uint8 kHeads[64] = {
     0,  0,  2,  3,  3,  5,  5,  7,   0,  0, 10,  3,  3,  5,  5, 15,
    16, 17, 18, 19, 20, 21, 22, 23,  24, 24, 26, 27, 27, 29, 30, 30,
    24, 24, 34, 27, 27, 37, 30, 30,  40, 41, 42, 43, 44, 45, 46, 47,
    48, 48, 50, 51, 52, 53, 53, 55,  48, 48, 58, 59, 60, 53, 53, 63,
  };
  return (s & 0x40) | kHeads[s & 63];
}

static bool OnMountain(int s) {
  s &= 0x3f;
  return s == 3 || s == 5 || s == 7;
}

// Which tiles and colours screen s needs: 0 for those that are loaded, else a number in g_looks + 1.
// The game's own routines make them; whatever they change is put back at once.
static Hd2dLook g_looks[kHd2dMaxLooks];

static int LookOf(int s, bool always) {
  static struct { bool used; uint8 tiles, colours, dark, mountain; } made[kHd2dMaxLooks];
  static uint8 ram[0x20000];
  static uint16 vram[0x8000];
  int cur = overworld_screen_index;
  s = HeadOf(s);
  uint8 tiles = kOverworldAuxTileThemeIndexes[s], colours = kOverworldBgPalettes[s];
  if (!always && OnMountain(s) == OnMountain(cur) && tiles == kOverworldAuxTileThemeIndexes[cur] && colours == kOverworldBgPalettes[cur])
    return 0;
  int k = 0;
  for (; k < kHd2dMaxLooks && made[k].used; k++) {
    if (made[k].tiles == tiles && made[k].colours == colours && made[k].dark == (s & 0x40) && made[k].mountain == OnMountain(s))
      break;
  }
  if (k == kHd2dMaxLooks)
    return 0;
  Hd2dLook *look = &g_looks[k];
  if (!made[k].used) {
    made[k].used = true, made[k].tiles = tiles, made[k].colours = colours, made[k].dark = s & 0x40, made[k].mountain = OnMountain(s);
    memcpy(ram, g_ram, sizeof(ram));
    memcpy(vram, g_zenv.vram, sizeof(vram));
    overworld_screen_index = s;
    savegame_is_darkworld = s & 0x40;
    main_tile_theme_index = s & 0x40 ? 0x21 : 0x20, aux_tile_theme_index = tiles;
    OverworldLoadScreensPaletteSet();
    Overworld_LoadPalettes(colours, 0);
    Palette_SetOwBgColor();
    memcpy(look->colours, aux_palette_buffer, sizeof(look->colours));
    DecompressAnimatedOverworldTiles(OnMountain(s) ? 0x58 : 0x5a);
    InitializeTilesets();
    memcpy(look->chars, &g_zenv.vram[0x2000], sizeof(look->chars));
    memcpy(look->chars + kHd2dMovingTile * 16, &g_ram[0x9000 + 0x1680], kHd2dMovingTiles * 32);
    memcpy(g_ram, ram, sizeof(ram));
    memcpy(g_zenv.vram, vram, sizeof(vram));
  }
  look->moves = OnMountain(s) == OnMountain(cur);
  return k + 1;
}

// Beyond the known map: mirror sideways, repeat the outermost strip up and down
// (upside down walls and trees would not make sense).
static int MirrorX(int v, int n, bool *flip) {
  *flip = v < 0 || v >= n;
  if (v < 0) v = -1 - v;
  if (v >= n) v = 2 * n - 1 - v;
  return v;
}
static int RepeatY(int v, int n) {
  const int strip = 8;
  if (v < 0) return strip - 1 - (-1 - v) % strip;
  if (v >= n) return n - strip + (v - n) % strip;
  return v;
}

// North of the mountain there is nothing but clouds. They are mirrored at the edge, as deep as there are any.
static bool IsSky(uint16 t16) {
  const uint16 *m = GetMap16toMap8Table() + (t16 & 0xfff) * 4;
  bool dark = (overworld_screen_index & 0x40) != 0;
  for (int k = 0; k < 4; k++) {
    int t = m[k] & 0x3ff;
    if (t == 0x16f || (t >= 0x1c5 && t <= 0x1df)) continue;
    if (dark ? t == 0x165 || t == 0x175 || (t >= 0x12b && t <= 0x12f && t != 0x12e) || (t >= 0x13b && t <= 0x13d) : t == 0x17f || t == 0x1e3) continue;
    return false;
  }
  return true;
}
static int SkyRow(int x, int v, bool *flip) {
  int deep = 0;
  while (deep < 8 && IsSky(dung_bg2[deep * 64 + x])) deep++;
  if (deep == 0) return RepeatY(v, 64);  // a building that goes on
  int k = (-1 - v) % (2 * deep);
  *flip = k < deep;
  return k < deep ? k : 2 * deep - 1 - k;
}

// Which of the special areas with a 3D view this is: 1 the clearing of the Master Sword, 2 the waterfall of the Zora,
// 3 the camp under the bridge.
static int SpecialArea(void) {
  static int in;
  // On the way out (step 36) the game forgets the room before the picture has faded.
  if (main_module_index != 11 || submodule_index != 36) {
    in = 0;
    if (!player_is_indoors && BYTE(overworld_screen_index) == 0x80 && dungeon_room_index == 0x180) in = 1;
    if (!player_is_indoors && BYTE(overworld_screen_index) == 0x81 && dungeon_room_index == 0x182) in = 2;
    if (!player_is_indoors && BYTE(overworld_screen_index) == 0x80 && dungeon_room_index == 0x181) in = 3;
  }
  return in;
}
static bool InGrove(void) { return SpecialArea() == 1; }

static void CaptureMap(Hd2dScene *s) {
  static uint16 words[kHd2dMaxCells * kHd2dMaxCells];
  static int32_t from[kHd2dMaxCells * kHd2dMaxCells];
  static uint8 look[kHd2dMaxCells * kHd2dMaxCells];
  int n16 = overworld_area_is_big ? 64 : 32;
  int m16 = kHd2dMargin / 2;
  int ax = overworld_offset_base_x * 8, ay = overworld_offset_base_y;
  int w = n16 * 2 + kHd2dMargin * 2;
  bool special = overworld_screen_index >= 0x80;
  int half = overworld_screen_index & 0x40;
  const bool open = Seamless_On(), was_open = s->open_world;
  const uint16 *map8 = GetMap16toMap8Table();
  const uint8 *attrs = GetMap8toTileAttr();
  // The shape of the clearing is made from its drawing, so it has to wait for its tiles.
  const bool grove = InGrove(), falls = SpecialArea() == 2, camp = SpecialArea() == 3;
  static uint32_t seen;
  uint32_t sum = grove ? 1 : falls ? 2 : 0;
  if (grove || falls) {  // only the tiles it is drawn with: others move all the time, and it must not be built again for them
    bool used[1024] = { false };
    for (int y = 0; y < (falls ? 64 : 32); y++)
      for (int x = 0; x < (falls ? 64 : 16); x++)
        for (int k = 0; k < 4; k++) used[map8[(dung_bg2[y * 64 + x] & 0xfff) * 4 + k] & 0x3ff] = true;
    for (int i = 0; i < 1024 * 16; i++)
      if (used[i >> 4] && (unsigned)((i >> 4) - kHd2dMovingTile) >= kHd2dMovingTiles) sum = sum * 31 + g_zenv.vram[(g_zenv.ppu->bgLayer[1].tileAdr + i) & 0x7fff];
  }
  if (falls) {
    // The shape of its shores and woods depends on the colours too. They are loaded later than the map. As long as
    // the blue of the shores and the green of the lawn are missing (loading, flashes), all stays as it is.
    bool blue = false, lawn = false;
    for (int i = 0; i < 128; i++) {
      const uint16 c = aux_palette_buffer[i] & 0x7fff;
      blue |= c == 10 << 10, lawn |= c == (9 | 19 << 5 | 9 << 10);
      if (i & 15) sum = sum * 31 + c;
    }
    if (!blue || !lawn) sum = seen;
  }
  const bool other = sum != seen;
  seen = sum;
  int looks[64];
  memset(looks, -1, sizeof(looks));

  // The game lets the new mouth of Turtle Rock shine through the old one. Here the old one stays until half of
  // that time is over, then dust hides the change.
  static uint16 mouth[16];
  const bool turtle = overworld_screen_index == 0x47, mouth_opens = turtle && trigger_special_entrance == 4;
  s->turtle = !turtle || !(save_ow_event_info[0x47] & 0x20) ? 0 : !mouth_opens || subsubmodule_index > 6 ? 1 : subsubmodule_index == 6 ? (256 - (turtlerock_ctr ? turtlerock_ctr : 256)) / 256.0f : 0;
  if (turtle && (!mouth_opens || subsubmodule_index < 6))
    for (int k = 0; k < 16; k++) mouth[k] = dung_bg2[(19 + (k >> 2)) * 64 + 15 + (k & 3)];
  s->gate_opens = overworld_screen_index == 0x43 && trigger_special_entrance == 5 && subsubmodule_index >= 4;

  for (int y = -m16; y < n16 + m16; y++) {
    for (int x = -m16; x < n16 + m16; x++) {
      uint16 t16;
      bool flip = false, repeated = false, upside_down = false;
      int looks_like = 0;
      int wx = ax / 16 + x, wy = ay / 16 + y;
      if (camp && (x < 16 || x >= 32 || y < 0 || y >= 16)) {
        // Under the bridge there is only this one screen. The water goes on to the sides as in a mirror, the rock
        // and the piers of the bridge go on above it.
        const int k = (x - 16) & 31, my = y < 0 ? y & 1 : y;
        // North of the screen there is bare rock: the piers of the bridge are not repeated up there, nor beside it.
        const int cx = 16 + (k < 16 ? k : 31 - k);
        const bool pier = y < 4 && ((cx >= 19 && cx < 21) || (cx >= 27 && cx < 29));
        const int mx = y < 0 || (pier && (x < 16 || x >= 32)) ? 24 : cx;
        flip = k >= 16;
        // South of it goes on the ground on top of the cliff.
        t16 = y >= 16 ? dung_bg2[14 * 64 + 23] : dung_bg2[my * 64 + mx];
      } else if (x >= 0 && y >= 0 && x < n16 && y < n16) {
        t16 = dung_bg2[y * 64 + x];
        if (mouth_opens && s->turtle < 0.5f && x >= 15 && x < 19 && y >= 19 && y < 23) t16 = mouth[(y - 19) * 4 + x - 15];
      } else if (!special && wx >= 0 && wy >= 0 && wx < 256 && wy < 256) {
        int s2 = (wy >> 5) << 3 | wx >> 5;
        if (looks[s2] < 0) looks[s2] = LookOf(half | s2, false);
        looks_like = looks[s2];
        const int head = HeadOf(s2);
        if (open) t16 = Seamless_Map(head)[(wy - (head >> 3) * 32) * 64 + wx - (head & 7) * 32];
        else t16 = WorldScreen(half | s2)[(wy & 31) * 32 + (wx & 31)];
      } else {
        int mx = MirrorX(x, n16, &flip);
        repeated = true;
        if (y < 0 && !special && OnMountain(overworld_screen_index)) {
          t16 = dung_bg2[SkyRow(mx, y, &upside_down) * 64 + mx];
        } else if (falls && y < 0) {
          // The woods in the north of the waterfall have no end, and the river goes on above it between its rocks.
          if (x >= 64) mx = IntMax(118 - x, 0), flip = true;
          const bool bank = mx == 55 || mx == 63;
          t16 = mx < 55 ? dung_bg2[mx] : dung_bg2[(4 + (y & 1)) * 64 + (bank ? (mx == 55 ? 56 : 62) : 58)];
        } else {
          t16 = dung_bg2[RepeatY(y, n16) * 64 + mx];
        }
        wx = ax / 16 + mx, wy = ay / 16 + RepeatY(y, n16);
      }
      const uint16 *m = map8 + (t16 & 0xfff) * 4;
      uint16 *d = &words[(y + m16) * 2 * w + (x + m16) * 2];
      int32_t *f = &from[(y + m16) * 2 * w + (x + m16) * 2];
      for (int k = 0; k < 4; k++)
        look[f - from + (k >> 1) * w + (k & 1)] = looks_like;
      for (int k = 0; k < 4; k++)
        f[(k >> 1) * w + (k & 1)] = special || (repeated && y != RepeatY(y, n16)) ? -1 : (wy * 2 + (k >> 1)) * 512 + wx * 2 + ((k & 1) ^ flip);
      if (flip)
        d[0] = m[1] ^ 0x4000, d[1] = m[0] ^ 0x4000, d[w] = m[3] ^ 0x4000, d[w + 1] = m[2] ^ 0x4000;
      else
        d[0] = m[0], d[1] = m[1], d[w] = m[2], d[w + 1] = m[3];
      if (upside_down) {
        for (int k = 0; k < 2; k++) {
          uint16 up = d[k];
          d[k] = d[w + k] ^ 0x8000, d[w + k] = up ^ 0x8000;
        }
      }
    }
  }
  s->looks = g_looks, s->blocks = map8, s->dark_world = (overworld_screen_index & 0x40) != 0;
  int x0 = ax - kHd2dMargin * 8, y0 = ay - kHd2dMargin * 8;
  s->open_world = open;
  s->num_views = open ? Seamless_Views(link_x_coord + 8, (int16)link_y_coord + 12, s->views, kSeamlessViews) : 0;
  if (other || open != was_open || s->grove != grove || s->falls != falls || s->camp != camp || s->indoors || s->w != w || s->x0 != x0 || s->y0 != y0 || memcmp(words, s->words, w * w * 2) != 0 || memcmp(look, s->look, w * w) != 0) {
    s->indoors = false, s->grove = grove, s->falls = falls, s->camp = camp, s->w = s->h = w, s->x0 = x0, s->y0 = y0;
    memcpy(s->words, words, w * w * 2);
    memcpy(s->from, from, w * w * 4);
    memcpy(s->look, look, w * w);
    for (int i = 0; i < w * w; i++) {
      uint8 a = attrs[words[i] & 0x1ff];
      if (a >= 0x10 && a < 0x1c)
        a |= words[i] >> 14 & 1;
      s->attr[i] = a;
    }
    // The square hole with stairs that all hidden entrances share. Two blocks by two.
    const uint16 *hole = map8 + 0x918 * 4;
    for (int y = 0; y + 4 <= w; y += 2) {
      for (int x = 0; x + 4 <= w; x += 2) {
        bool same = true;
        for (int k = 0; k < 16 && same; k++)
          same = words[(y + (k >> 3) * 2 + (k >> 1 & 1)) * w + x + (k >> 2 & 1) * 2 + (k & 1)] == hole[k];
        for (int k = 0; k < 16 && same; k++)
          s->attr[(y + (k >> 2)) * w + x + (k & 3)] = k ? kHd2dAttr_StairwellPart : kHd2dAttr_Stairwell;
      }
    }
    s->map_version++;
  }
}

// Inside: the room the game has unpacked, 64 x 64 cells with nothing around it. Where the upper layer
// is open (0x1c) one sees the floor below, which lies in the other layer.
static bool IsBlank(int word) {
  const uint16 *d = &g_zenv.vram[(g_zenv.ppu->bgLayer[1].tileAdr + (word & 0x3ff) * 16) & 0x7fff];
  int any = 0;
  for (int i = 0; i < 16; i++) any |= d[i];
  return !any;
}

float g_hd2d_dev_zoom = 1;
int g_hd2d_dev_tick = -1;
float g_hd2d_dev_hidden = -1;
void Dungeon_LoadAttributeTable();

typedef struct RoomData {
  uint16 words[64 * 64];
  uint8 attr[64 * 64], low[64 * 64];
  uint16 under[64 * 64];
  int number, group;
  bool early;  // its collision types are not ready yet
  uint8 pipe[64 * 64];
  int num_mouths;
  uint16 mouths[kHd2dMaxMouths];
  int num_bars;
  uint16 bars[4];
} RoomData;

// The pipes of Turtle Rock lie on top of the drawing. They become objects of their own, see pipes.cpp, and here the
// ground below them is put back: from the lower floor, or like the cells beside them.
static uint16 pipe_mouth[24], pipe_piece[2];  // their drawing: a mouth that opens to the north, and what goes down from it
static void TakePipes(uint16 *words, uint8 *attr, uint8 *low, RoomData *r) {
  static const uint8 kSize[4][2] = { { 4, 6 }, { 4, 6 }, { 6, 4 }, { 6, 4 } };
  memset(r->pipe, 0, sizeof(r->pipe)), memset(r->mouths, 0, sizeof(r->mouths)), r->num_mouths = 0;
  memset(r->bars, 0, sizeof(r->bars)), r->num_bars = 0;
  for (int i = 0; i + 4 * 64 < 64 * 64 && r->num_bars < 4; i++) {
    const uint16 *b = &dung_bg1[i];
    if ((i & 63) <= 48 && b[0] == 0x298d && b[1] == 0x298e && b[15] == 0x698d && b[64 + 2] == 0x299e && b[128 + 1] == 0x298f && b[192 + 2] == 0x299d) r->bars[r->num_bars++] = i;
  }
  for (int i = 0; i < 64 * 64; i++) {
    const int x = i & 63, y = i >> 6;
    for (int way = 0; way < 4 && r->num_mouths < kHd2dMaxMouths; way++) {
      if (x + kSize[way][0] > 64 || y + kSize[way][1] > 64) continue;
      // Its outer corners and the first cells of the way through it.
      static const uint16 kCorner[4][2] = { { 0x1a6, 0x1a7 }, { 0x1a0, 0x186 }, { 0x1a4, 0x18c }, { 0x1a1, 0x189 } };
      static const uint8 kWay[4] = { 3 * 64 + 1, 2 * 64 + 1, 64 + 2, 64 + 3 };
      if ((words[i] & 0x1fff) != (0x1400 | kCorner[way][0]) || (words[i + 1] & 0x1fff) != (0x1400 | kCorner[way][1]) || attr[i + kWay[way]] != 0xbe) continue;
      if (way == 0) memcpy(&pipe_mouth[0], &words[i], 8);
      if (way == 0) for (int k = 1; k < 6; k++) memcpy(&pipe_mouth[k * 4], &words[i + k * 64], 8);
      r->mouths[r->num_mouths++] = x | y << 6 | way << 12;
    }
  }
  if (!r->num_mouths) return;
  for (int i = 0; i < 64 * 64; i++) {
    if (attr[i] >= 0xb0 && attr[i] <= 0xbe) r->pipe[i] = attr[i];
    if ((words[i] & 0x3ff) == 0x190 && attr[i] == 0xb0 && !(words[i] & 0xc000) && (words[i + 1] & 0x3ff) == 0x190) pipe_piece[0] = words[i], pipe_piece[1] = words[i + 1];
    const int t = words[i] & 0x1fff;
    if (attr[i] == 0 && (t == 0x18ca || t == 0x18cb || t == 0x18da || t == 0x18db)) attr[i] = kHd2dAttr_Rock;
  }
  for (int m = 0; m < r->num_mouths; m++) {
    const int at = r->mouths[m] & 0xfff, way = r->mouths[m] >> 12;
    for (int k = 0; k < 24; k++) r->pipe[at + k / kSize[way][0] * 64 + k % kSize[way][0]] = kHd2dPipe_Mouth;
  }
  // Below the mouths lies the floor in front of them, which repeats every two cells.
  for (int m = 0; m < r->num_mouths; m++) {
    const int at = r->mouths[m] & 0xfff, way = r->mouths[m] >> 12, w = kSize[way][0];
    for (int k = 0; k < 24; k++) {
      const int dx = k % w, dy = k / w, i = at + dy * 64 + dx;
      const int from = way == 0 ? i - (dy / 2 + 1) * 2 * 64 : way == 1 ? i + ((5 - dy) / 2 + 1) * 2 * 64 : way == 2 ? i - (dx / 2 + 1) * 2 : i + ((5 - dx) / 2 + 1) * 2;
      words[i] = words[from], attr[i] = 0, low[i] = 0;
    }
  }
  // Some of these cells may be things that stand in front. Then any plain floor beside them does.
  static uint8 old_attr[64 * 64], old_low[64 * 64];
  static uint16 old_words[64 * 64];
  memcpy(old_attr, attr, sizeof(old_attr)), memcpy(old_low, low, sizeof(old_low)), memcpy(old_words, words, sizeof(old_words));
  for (int i = 0; i < 64 * 64; i++) {
    if (r->pipe[i] <= kHd2dPipe_Mouth) continue;
    const int x = i & 63, y = i >> 6;
    // What lies beside it in the four directions, two cells away or more, so that patterns go on.
    int found[4], n_low = 0, n = 0;
    for (int k = 0; k < 4; k++) {
      const int dx = (k == 0) - (k == 1), dy = (k == 2) - (k == 3);
      found[k] = -1;
      for (int d = 2; d < 14 && found[k] < 0; d += 2) {
        const int cx = x + dx * d, cy = y + dy * d;
        if (cx < 0 || cy < 0 || cx > 63 || cy > 63) break;
        if (r->pipe[cy * 64 + cx] <= kHd2dPipe_Mouth) found[k] = cy * 64 + cx;
      }
      if (found[k] >= 0) n++, n_low += old_low[found[k]];
    }
    const bool upright = r->pipe[i] == 0xb0 || (r->pipe[i] > 0xb1 && r->pipe[i] < 0xb6) || r->pipe[i] >= 0xbd;
    const int first = upright ? 0 : 2, second = 2 - first;  // across it, and along it
    const int a = found[first], b = found[first + 1];
    #define SAME(p, q) (old_low[p] == old_low[q] && old_attr[p] == old_attr[q])
    #define FENCE(p) (!old_low[p] && (old_attr[p] == 2 || old_attr[p] == 3))
    int from = -1;
    if (a >= 0 && b >= 0 && SAME(a, b) && !FENCE(a)) from = b;
    else if (a >= 0 && b >= 0 && FENCE(a) != FENCE(b)) from = FENCE(a) ? b : a;
    else {
      const int c = found[second], d = found[second + 1];
      const bool fences = a >= 0 && b >= 0 && FENCE(a) && FENCE(b);
      // Between two fences it is floor, else it runs along an edge, and the floor at its mouth says nothing.
      if (c >= 0 && !FENCE(c) && (fences ? old_attr[c] == 0 : old_attr[c] != 0 || old_low[c])) from = c;
      if (d >= 0 && !FENCE(d) && (fences ? old_attr[d] == 0 : old_attr[d] != 0 || old_low[d]) && (from < 0 || abs(d - i) < abs(from - i))) from = d;
      if (from < 0) from = c >= 0 && !FENCE(c) ? c : d >= 0 && !FENCE(d) ? d : b >= 0 ? b : a;
    }
    #undef SAME
    #undef FENCE
    if (from < 0) continue;
    if (old_low[from] || (n_low * 2 > n)) low[i] = 1, words[i] = dung_bg1[i], attr[i] = dung_bg1_attr_table[i];
    else words[i] = old_words[from], attr[i] = old_attr[from], low[i] = 0;
  }
}

// The game walks its lists of stairs until it meets the exact number. Between two rooms these numbers may not
// fit together yet, and it would run on through all of the memory.
static bool Rising(const uint16 *n, int count) {
  int last = 0;
  for (int k = 0; k < count; k++) {
    if ((n[k] & 1) || n[k] < last || n[k] > 128) return false;
    last = n[k];
  }
  return true;
}
static bool CanLoadAttributes() {
  const uint16 between[] = { dung_num_inter_room_upnorth_stairs, dung_num_wall_upnorth_spiral_stairs, dung_num_wall_upnorth_spiral_stairs_2,
    dung_num_inter_room_upnorth_straight_stairs, dung_num_inter_room_upsouth_straight_stairs, dung_num_inter_room_southdown_stairs,
    dung_num_wall_downnorth_spiral_stairs, dung_num_wall_downnorth_spiral_stairs_2, dung_num_inter_room_downnorth_straight_stairs,
    dung_num_inter_room_downsouth_straight_stairs };
  const uint16 first = dung_num_inroom_upnorth_stairs ? dung_num_inroom_upnorth_stairs : dung_num_inroom_southdown_stairs ? dung_num_inroom_southdown_stairs : dung_num_interpseudo_upnorth_stairs;
  const uint16 inside[] = { first, dung_some_stairs_unk4 }, water[] = { dung_num_inroom_upnorth_stairs_water, dung_num_activated_water_ladders }, stars = dung_num_star_shaped_switches;
  const uint16 things[] = { dung_misc_objs_index, dung_index_of_torches }, chests[] = { dung_num_chests_x2, dung_num_bigkey_locks_x2 };
  return Rising(things, 2) && Rising(chests, 2) && Rising(between, 10) && Rising(inside, 2) && Rising(water, 2) && Rising(&stars, 1);
}

// The scene after a boss of the dark world: the room is gone, and the crystal with the maiden is a picture that
// the game computes on the upper layer.
static int MaidenOfCrystal(void) {
  for (int k = 0; k < 16 && player_is_indoors; k++) if (sprite_type[k] == 0xab && sprite_state[k]) return k;
  return -1;
}
static bool InCrystalScene(void) {
  if (main_module_index == 22) return true;  // she and the crystal are gone, he raises his sword in the dark
  return (main_module_index == 7 && submodule_index == 0x18 && subsubmodule_index > 0) || MaidenOfCrystal() >= 0;
}

// The room the picture shows. Once the prize of a boss is taken the game already names the room it will leave
// the dungeon from, while Link still stands in the old one and raises his sword.
static int RoomHere(void) {
  const bool won = main_module_index == 19 || main_module_index == 22;
  return won ? (link_y_coord >> 9) << 4 | (link_x_coord >> 9 & 15) : dungeon_room_index;
}

// Where the lower floor goes on below the upper one, so that one can walk under it. Below most walls there is a
// strip of floor as well: it only counts together with some of the floor above.
static void FindUnder(uint16 *under) {
  static uint8 state[64 * 64];  // 1: lower floor one can get to
  static uint16 way[64 * 64];
  const int kStep[4] = { -1, 1, -64, 64 };
  int n = 0;
  memset(state, 0, sizeof(state)), memset(under, 0, 64 * 64 * 2);
#define IS_FLOOR(i) (dung_bg1_attr_table[i] == 0 || dung_bg1_attr_table[i] == 9)
  for (int i = 0; i < 64 * 64; i++) if (dung_bg2_attr_table[i] == 0x1c && IS_FLOOR(i)) state[i] = 1, way[n++] = i;
  while (n) {
    const int i = way[--n];
    for (int k = 0; k < 4; k++) {
      const int j = i + kStep[k];
      if (j < 0 || j >= 64 * 64 || (k < 2 && (j ^ i) & ~63) || state[j] || !IS_FLOOR(j)) continue;
      state[j] = 1, way[n++] = j;
    }
  }
  for (int i = 0; i < 64 * 64; i++) {
    if (state[i] != 1 || dung_bg2_attr_table[i] == 0x1c) continue;
    int num = 0, floor = 0;
    way[num++] = i, state[i] = 2;
    for (int q = 0; q < num; q++) {
      floor += dung_bg2_attr_table[way[q]] == 0;
      for (int k = 0; k < 4; k++) {
        const int j = way[q] + kStep[k];
        if (j < 0 || j >= 64 * 64 || (k < 2 && (j ^ way[q]) & ~63) || state[j] != 1 || dung_bg2_attr_table[j] == 0x1c) continue;
        state[j] = 2, way[num++] = j;
      }
    }
    if (floor < 8) continue;
    // An abyss beside it goes on below the bridge as well.
    for (int q = 0; q < num; q++) {
      under[way[q]] = dung_bg1[way[q]];
      for (int k = 0; k < 4; k++) {
        const int j = way[q] + kStep[k];
        if (j < 0 || j >= 64 * 64 || (k < 2 && (j ^ way[q]) & ~63) || state[j] || dung_bg1_attr_table[j] != 0x20 || dung_bg2_attr_table[j] == 0x1c) continue;
        state[j] = 2, way[num++] = j;
      }
    }
  }
#undef IS_FLOOR
}

// The two layers of the unpacked room as one.
static void Unpack(uint16 *words, uint8 *attr, uint8 *low, bool crystal) {
  for (int i = 0; i < 64 * 64; i++) {
    words[i] = dung_bg2[i], attr[i] = dung_bg2_attr_table[i], low[i] = attr[i] == 0x1c;
    if (crystal) continue;
    if (low[i]) {
      attr[i] = dung_bg1_attr_table[i];
      if (IsBlank(words[i])) words[i] = dung_bg1[i];
      else if (attr[i] == 0) attr[i] = 1;  // the front of the upper floor is drawn over the lower one
    } else if (attr[i] != 0x20 && IsBlank(words[i])) words[i] = dung_bg1[i];  // steps between the layers
  }
  // In the corner of an abyss the game marks a single cell of 8 pixels as floor or rail. It is too small to stand on,
  // and what is drawn there is the corner of the wall going down.
  for (int i = 64; i < 64 * 63; i++)
    if (attr[i] != 0x20 && attr[i - 1] == 0x20 && attr[i + 1] == 0x20 && attr[i - 64] == 0x20 && attr[i + 64] == 0x20) attr[i] = 0x20;
}

// ---- A way without a door leads on into the next room. That room is shown as well, so that one does not look at
// the lid where the way goes on. It is unpacked aside by the game's own loader, and the game's memory is put back.
typedef struct NextRoom {
  RoomData room;
  int group;
  bool loaded;
} NextRoom;
static const int kSideStep[4] = { -16, 16, -1, 1 };  // north, south, west, east

// The cell number k along one side of a room.
static int Border(int side, int k) { return side == 0 ? k : side == 1 ? 63 * 64 + k : side == 2 ? k * 64 : k * 64 + 63; }

static void UnpackNeighbour(int number, RoomData *d) {
  static uint8 memory[0x20000];
  static RoomData pipes;
  memcpy(memory, g_ram, sizeof(memory));
  dungeon_room_index = number;
  Dungeon_LoadRoom();
  d->number = -1;
  if (CanLoadAttributes()) {
    Dungeon_LoadAttributeTable();
    Unpack(d->words, d->attr, d->low, false);
    FindUnder(d->under);
    TakePipes(d->words, d->attr, d->low, &pipes);
    memcpy(d->pipe, pipes.pipe, sizeof(d->pipe)), memcpy(d->mouths, pipes.mouths, sizeof(d->mouths)), d->num_mouths = pipes.num_mouths;
    memcpy(d->bars, pipes.bars, sizeof(d->bars)), d->num_bars = pipes.num_bars;
    d->number = number;
  }
  memcpy(g_ram, memory, sizeof(memory));
}

// The neighbours behind the open ways, the closest one to Link in the north or south and the closest in the west or
// east: both fit into the map beside this room. found[0] comes first, NULL: there is none.
static int OpenNeighbours(const RoomData *now, int group, int lx, int ly, const NextRoom *found[2]) {
  static NextRoom sides[4];
  static int room = -1, part = -1;
  if (room != now->number || part != group) {
    room = now->number, part = group;
    for (int side = 0; side < 4; side++) sides[side].loaded = false;
  }
  int best[2] = { 1 << 30, 1 << 30 };
  found[0] = found[1] = NULL;
  for (int side = 0; side < 4; side++) {
    // Not beyond the edge of the map of all rooms.
    if ((side == 0 && room < 16) || (side == 1 && (room & 0xf0) == 0xf0) || (side == 2 && !(room & 15)) || (side == 3 && (room & 15) == 15)) continue;
    int open[64], n = 0;
    for (int k = 0; k < 64; k++) if (now->attr[Border(side, k)] == 0 && now->attr[Border(side ^ 1, k)] != 0xff) open[n++] = k;
    if (!n) continue;
    NextRoom *next = &sides[side];
    if (!next->loaded) {
      next->loaded = true, next->group = -1;
      // Is this floor a part of what Link sees, and does it go on over there?
      int at = -1;
      for (int i = 0; i < n && at < 0; i++) {
        const int c = Border(side, open[i]);
        if (Hd2dRoom_Group(now->words, now->attr, now->low, c & 63, c >> 6, 2) == group) at = open[i];
      }
      next->room.number = -1;
      if (at >= 0) {
        UnpackNeighbour(room + kSideStep[side], &next->room);
        const int c = Border(side ^ 1, at);
        if (next->room.number >= 0 && next->room.attr[c] == 0)
          next->group = Hd2dRoom_Group(next->room.words, next->room.attr, next->room.low, c & 63, c >> 6, 2);
      }
    }
    if (next->group < 0) continue;
    for (int i = 0; i < n; i++) {
      const int c = Border(side, open[i]), dx = (c & 63) - lx, dy = (c >> 6) - ly, far = dx * dx + dy * dy;
      if (far < best[side >> 1] && next->room.attr[Border(side ^ 1, open[i])] == 0) best[side >> 1] = far, found[side >> 1] = next;
    }
  }
  if (!found[0]) found[0] = found[1], found[1] = NULL;
  return (found[0] != NULL) + (found[1] != NULL);
}

static void CaptureRoom(Hd2dScene *s) {
  const int here = RoomHere();
  static RoomData rooms[2];  // the current one, the one before it
  static uint16 words[64 * 64], last_words[64 * 64];
  static uint8 attr[64 * 64], low[64 * 64], last_attr[64 * 64];
  static uint16 last_bg2[64 * 64], under[64 * 64];
  static bool both;
  enum { kEdge = 16 };
  RoomData *now = &rooms[0], *before = &rooms[1];
  const bool moving = main_module_index == 7 && (submodule_index == 1 || submodule_index == 2);
  // Stairs, falling and warping: the game names the next room long before the old one has faded out.
  const int sub = main_module_index == 7 ? submodule_index : 0;
  const bool leaving = sub == 6 || sub == 7 || sub == 14 || (sub >= 17 && sub <= 19) || sub == 21;
  // On the way the game works out the collision types of the next room bit by bit. Do it at once, and
  // leave its memory as it was.
  static uint8 memory[0x20000];
  const bool ahead = (sub == 2 || leaving) && here != now->number && now->number >= 0 && overworld_map_state < 5 &&
                     memcmp(dung_bg2, last_bg2, sizeof(last_bg2)) == 0;
  const bool fresh = memcmp(dung_bg2, last_bg2, sizeof(last_bg2)) != 0;
  memcpy(last_bg2, dung_bg2, sizeof(last_bg2));
  const bool story = main_module_index == 26 || main_module_index == 20;  // there the game never does
  const bool load = (ahead || (now->early && overworld_map_state < 5) || story) && CanLoadAttributes();
  if (load) {
    memcpy(memory, g_ram, sizeof(memory));
    if (story) Init_LoadDefaultTileAttr(), Dungeon_LoadCustomTileAttr();
    Dungeon_LoadAttributeTable();
  }
  const bool crystal = InCrystalScene();
  Unpack(words, attr, low, crystal);
  // The chests of the shops: the game notes an opened one two rows too low, only the picture is right.
  if (!moving && !leaving && here == now->number)
    for (int i = 0; i + 4 * 64 < 64 * 64; i++) {
      if (attr[i] != 2 || (words[i] & 0x3ff) != 0x1e1 || (words[i + 1] & 0x3ff) != 0x1e1 || (i & 63) == 63) continue;
      for (int k = 0; k < 8; k++) {
        const int c = i + (k & 1) + (k >> 1) * 64;
        words[c] = g_zenv.vram[Dungeon_MapVramAddrNoSwap(c) & 0x7fff];
      }
    }
  if (crystal) memset(under, 0, sizeof(under));
  else FindUnder(under);
  static RoomData pipes;
  TakePipes(words, attr, low, &pipes);
  if (load) memcpy(g_ram, memory, sizeof(memory));
  if (here == 0x10b)  // the gate of the dam is open: the game still thinks of it as a wall
    for (int i = 0; i < 64 * 64; i++) {
      const int t = words[i] & 0x3ff;
      if (attr[i] == 2 && (t == 0x71 || t == 0xca || t == 0xcb || t == 0xda || t == 0xdb)) attr[i] = t == 0x71 ? 4 : 0;
      // Its wings are flat pictures on the slopes, below them the channel goes on as it does further south.
      const int x = i & 63, y = i >> 6;
      if (x >= 39 && x < 49 && y >= 12 && y < 16) {
        const int mid = words[12 * 64 + 43] & 0x3ff;
        if (mid < 0x184 || mid > 0x1a9) attr[i] = attr[i + 4 * 64];
      }
    }
  const bool steady = !fresh && !memcmp(words, last_words, sizeof(words)) && !memcmp(attr, last_attr, sizeof(attr));
  memcpy(last_words, words, sizeof(words)), memcpy(last_attr, attr, sizeof(attr));
  if (!s->indoors) now->number = -1;
  // The next room is unpacked in several steps. Until it is ready the old one stays.
  if (now->number < 0 || !(moving || leaving) || steady) {
    // On stairs single cells change as well, to hide Link behind the wall.
    int changed = 0;
    for (int i = 0; i < 64 * 64; i++) changed += ((words[i] ^ now->words[i]) & ~0x2000) != 0;
    const bool other = changed > (leaving ? 100 : 0);
    if (now->number != here && (other || !(moving || leaving) || now->number < 0)) {
      const int dx = (here & 15) - (now->number & 15), dy = (here >> 4) - (now->number >> 4);
      both = moving && now->number >= 0 && abs(dx) + abs(dy) == 1;
      *before = *now;
      now->number = here, now->group = -1, now->early = ahead;
    }
    if (now->number == here)
      memcpy(now->words, words, sizeof(words)), memcpy(now->attr, attr, sizeof(attr)), memcpy(now->low, low, sizeof(low)), memcpy(now->under, under, sizeof(under)),
      memcpy(now->pipe, pipes.pipe, sizeof(now->pipe)), memcpy(now->mouths, pipes.mouths, sizeof(now->mouths)), now->num_mouths = pipes.num_mouths;
      memcpy(now->bars, pipes.bars, sizeof(now->bars)), now->num_bars = pipes.num_bars;
  }
  if (!moving) both = false;
  if (!moving && !leaving) now->early = false;
  const int rx = (now->number & 15) * 512, ry = (now->number >> 4) * 512;
  const int lx = IntMin(IntMax((link_x_coord - rx + 8) >> 3, 0), 63), ly = IntMin(IntMax((link_y_coord - ry + 18) >> 3, 0), 63);
  int group = Hd2dRoom_Group(now->words, now->attr, now->low, lx, ly, moving && both ? 12 : 4);
  if (group < 0) group = now->group;
  if (group < 0) group = Hd2dRoom_Group(now->words, now->attr, now->low, lx, ly, 40);
  // On the way into another part of the same room both can be seen.
  static int other_group, seen_x, seen_y;
  const int way_x = BG2HOFS_copy2 - seen_x, way_y = BG2VOFS_copy2 - seen_y;
  seen_x = BG2HOFS_copy2, seen_y = BG2VOFS_copy2;
  if (!moving || both) other_group = group;
  else if (group != now->group && now->group >= 0) other_group = now->group;
  else if (other_group == group && abs(way_x) < 32 && abs(way_y) < 32)
    for (int d = 4; d < 20 && other_group == group; d++) {
      const int x = lx + d * IntMin(IntMax(way_x, -1), 1), y = ly + d * IntMin(IntMax(way_y, -1), 1);
      const int g = way_x || way_y ? Hd2dRoom_Group(now->words, now->attr, now->low, x, y, 2) : -1;
      if (g >= 0) other_group = g;
    }
  now->group = group;
  static int wet_group = -1, wet_from, wet_room;
  if (main_module_index == 7 && submodule_index == 12 && !both) {  // show where the water runs in
    if (wet_group < 0)
      for (int i = 0; i < 64 * 64 && wet_group < 0; i++) {
        const int x = i & 63, y = i >> 6;
        if ((x ^ lx) & 32 || (y ^ ly) & 32 || dung_bg1_attr_table[i] == 0x1c || IsBlank(dung_bg1[i])) continue;
        const int g = Hd2dRoom_Group(now->words, now->attr, now->low, x, y, 6);
        if (g >= 0 && g != group) wet_group = g, wet_from = group, wet_room = now->number;
      }
  } else if (wet_group >= 0 && (now->number != wet_room || group != wet_from)) wet_group = -1;
  if (wet_group >= 0 && !both && other_group == group) other_group = wet_group;
  if (other_group < 0) other_group = group;

  const NextRoom *side[2] = { NULL, NULL };
  const int sides = !both && !moving && !leaving && !crystal && main_module_index == 7 && here == now->number && (uint8)cur_palace_index_x2 != 0xff && group >= 0
      ? OpenNeighbours(now, group, lx, ly, side) : 0;
  const int num = both ? 2 : 1 + sides, w = 64 * 2 + 2 * kEdge;
  const RoomData *shown[3] = { now, both ? before : sides ? &side[0]->room : NULL, sides > 1 ? &side[1]->room : NULL };
  int left = rx, top = ry;
  for (int k = 1; k < num; k++) left = IntMin(left, (shown[k]->number & 15) * 512), top = IntMin(top, (shown[k]->number >> 4) * 512);
  const int x0 = left - kEdge * 8, y0 = top - kEdge * 8;
  static Hd2dScene next;
  next.num_rooms = num;
  memset(next.words, 0, w * w * 2), memset(next.attr, 1, w * w);
  for (int k = 0; k < next.num_rooms; k++) {
    Hd2dRoom *r = &next.rooms[k];
    const RoomData *d = shown[k];
    const NextRoom *beside = k && !both ? side[k - 1] : NULL;
    r->number = d->number;
    r->x = ((r->number & 15) * 512 - x0) >> 3, r->y = ((r->number >> 4) * 512 - y0) >> 3;
    r->group = beside ? beside->group : d->group, r->group2 = k ? r->group : other_group;
    // Castle prison: the upper return path overlooks the guard platform across the pit.
    if (r->number == 0x82) {
      const int platform = Hd2dRoom_Group(d->words, d->attr, d->low, 18, 12, 4);
      if (platform >= 0 && r->group2 == r->group) r->group2 = platform;
    }
    memcpy(r->low, d->low, sizeof(r->low)), memcpy(r->under, d->under, sizeof(r->under));
    memcpy(r->pipe, d->pipe, sizeof(r->pipe)), memcpy(r->mouths, d->mouths, sizeof(r->mouths)), r->num_mouths = d->num_mouths;
    memcpy(r->bars, d->bars, sizeof(r->bars)), r->num_bars = d->num_bars;
    if (r->num_bars) next.words[8] = 0x298e, next.words[9] = 0x299e, next.words[w + 9] = 0x299f;
    if (r->num_mouths)  // their drawing goes into the margin
      for (int i = 0; i < 24; i++) next.words[(i >> 2) * w + (i & 3)] = pipe_mouth[i], next.words[(i >> 2) * w + 4 + (i & 1)] = pipe_piece[i & 1];
    for (int y = 0; y < 64; y++) memcpy(&next.words[(r->y + y) * w + r->x], &d->words[y * 64], 128), memcpy(&next.attr[(r->y + y) * w + r->x], &d->attr[y * 64], 64);
    Hd2dRoom_Furniture(&next.words[r->y * w + r->x], &next.attr[r->y * w + r->x], w);
    // A mound in the dark palace: its two strips lie on top, as high as the walkways, and all around it goes
    // down into the abyss. It is drawn dark enough to lie flat like the abyss itself.
    if (r->number == 0x2a) {
      uint8 *at = &next.attr[r->y * w + r->x];
      for (int x = 21; x < 45; x += 23) next.words[(r->y + 44) * w + r->x + x] = next.words[(r->y + 43) * w + r->x + x], at[44 * w + x] = 0x20;  // its corners have holes
      for (int y = 46; y < 56; y++) memset(&at[y * w + 23], 0x20, 20);
      memset(&at[56 * w + 25], 4, 16), memset(&at[57 * w + 25], 1, 16), memset(&at[58 * w + 25], 0x28, 16);  // the wall behind it
    }
  }
  if (s->indoors && s->w == w && s->x0 == x0 && s->y0 == y0 && s->num_rooms == next.num_rooms && !memcmp(s->rooms, next.rooms, sizeof(Hd2dRoom) * next.num_rooms) &&
      !memcmp(s->words, next.words, w * w * 2) && !memcmp(s->attr, next.attr, w * w))
    return;
  s->indoors = true, s->w = s->h = w, s->x0 = x0, s->y0 = y0, s->dark_world = false, s->skulls = is_in_dark_world;
  s->num_rooms = next.num_rooms, memcpy(s->rooms, next.rooms, sizeof(Hd2dRoom) * next.num_rooms);
  memcpy(s->words, next.words, w * w * 2), memcpy(s->attr, next.attr, w * w);
  memset(s->look, 0, w * w), memset(s->from, -1, w * w * 4);
  s->map_version++;
}

// ----------------------------------------------------------------- sprites --
static bool IsShadow(const OamEnt *o) {
  // The round blob under figures. The 3D view casts real shadows instead.
  return (o->charnum == 0x6c || o->charnum == 0x38) && (o->flags & 0xf) == 8;
}

// Bosses and the like bring a dark spot of their own, made of other tiles or in other colours.
static bool IsPaintedShadow(int k, const OamEnt *o) {
  switch (sprite_type[k]) {
  case 0x53: return o->charnum == 0xe4;  // armos knight
  case 0xc1: return o->charnum == 0x6c;  // Zelda above the altar
  case 0x54: case 0x88: case 0x8c: case 0x90: case 0xbd: return o->charnum == 0x6c;  // lanmola, mothula, arrghus, wall master, vitreous
  }
  return false;
}

// Each ring of a lanmola is as high as the head was when it was there. Returns that height, -1: not a ring.
// Rooms can have two floors, one above the other. Is this figure on the lower one?
static bool PartBelow(int kind, int k) {
  if (!player_is_indoors) return false;
  switch (kind) {
  case kHd2dOwner_Sprite: return (sprite_floor[k & 15] & 1) != 0;
  case kHd2dOwner_Ancilla: return k < 10 && (ancilla_floor[k] & 1) != 0;
  case kHd2dOwner_Garnish: return k < 30 && (garnish_floor[k] & 1) != 0;
  case kHd2dOwner_Link: return (link_is_on_lower_level & 1) != 0;
  case kHd2dOwner_Follower: return (tagalong_layerbits[tagalong_var2 % 20] & 0xc) == 4;
  }
  return false;
}

static int RingHeight(int k, int x, int y) {
  if (sprite_type[k] != 0x54 || k > 2) return -1;
  for (int j = k * 64; j < k * 64 + 64; j++)
    if (!sign8(beamos_x_hi[j]) && moldorm_x_lo[j] == (uint8)x && (uint8)(moldorm_y_lo[j] - beamos_x_hi[j]) == (uint8)y) return beamos_x_hi[j];
  return -1;
}

// Worms creep over the ground. Seen from above their balls lie one behind the other, so each one stands
// at its own place. Returns the ball the piece belongs to, the head with its eyes is 0; -1: not such a worm.
enum { kWormBalls = 5 };
static int WormBall(int k, int piece) {
  if (sprite_state[k] < 9 && sprite_state[k] != 4) return -1;
  if (sprite_type[k] == 0x09) return piece < 6 ? 0 : piece < 10 ? 1 : piece < 14 ? 2 : IntMin(piece - 11, 4);  // moldorm
  if (sprite_type[k] == 0x18) return piece < 3 ? 0 : IntMin(piece - 2, 4);  // the small one
  return -1;
}

// Size in cells if sprite k is a stone or bush that Link carries or has thrown, else 0.
static int LooseStoneSize(int k) {
  if (sprite_type[k] != 0xec || (sprite_state[k] != 9 && sprite_state[k] != 10))
    return 0;
  int what = sprite_C[k];
  return what == 6 || what == 7 ? 4 : what == 1 || what == 5 || what == 2 || what == 4 || what == 0 ? 2 : 0;  // 2 and 4 are bushes, 0 is a sign; in rooms all of these are pots
}

static Hd2dJump g_jump;
static int g_jump_lift;  // how far his feet are above the row where he will land

static void FollowJump(void) {
  static int before_y, moved;
  static uint8 start;
  const int y = link_y_coord, z = (int16)link_z_coord;
  // Only jumps down: straight and diagonally. The others keep him where he is.
  const bool down = link_player_handler_state == 11 || link_player_handler_state == kPlayerState_JumpOffLedgeDiag;
  if (!down || link_auxiliary_state != 2 || player_is_indoors) {
    g_jump.on = false, g_jump_lift = 0, before_y = y;
    return;
  }
  if (!g_jump.on) g_jump.on = true, g_jump.id++, moved = 0, start = frame_counter;
  if (y - before_y > 6 && z > 6) moved = y - before_y, g_jump.id++;
  before_y = y;
  // The rest of the way, like in Link_MovePosition.
  int n = 0, vz = (int8)link_actual_vel_z, h = z * 16;
  for (; n < 120; n++) {
    vz = IntMax(vz - 2, -96), h += vz;
    if (h < 0 && vz < 0) break;
  }
  const uint8 gone = frame_counter - start;
  g_jump.x = link_x_coord + 8 + n * (int8)link_actual_vel_x / 16.0f, g_jump.y = y + 24 + n * (int8)link_actual_vel_y / 16.0f;
  g_jump_lift = moved ? IntMax(IntMin(z, moved), 0) : 0;
  g_jump.left = moved ? g_jump_lift : n * (n + 2.0f * gone);
}

// Sparks, stars and dust that come from what Link holds in his hands. They are a part of his figure.
static bool IsHeldByLink(int k) {
  if (ancilla_type[k] == 0x05) return !ancilla_aux_timer[k];  // a boomerang before the throw
  if (ancilla_type[k] == 0x22) return ancilla_step[k] != 1;  // a new item over his head, but not out of a chest
  if (ancilla_type[k] == 0x3e) return true;  // the crystal that rises from his hands
  switch (ancilla_type[k]) {
  case 0x35:  // the Master Sword
  case 0x0d: case 0x16: case 0x1a: case 0x1b: case 0x26: case 0x2a: case 0x2b: case 0x30: case 0x31: case 0x3b: case 0x3c: {
    const int dx = (int16)((ancilla_x_lo[k] | ancilla_x_hi[k] << 8) - link_x_coord), dy = (int16)((ancilla_y_lo[k] | ancilla_y_hi[k] << 8) - link_y_coord);
    return dx > -56 && dx < 56 && dy > -56 && dy < 56;
  }
  }
  return false;
}

// Pieces of plants among the figures: what flies off a bush or high grass that is cut or bursts, the tuft
// from which a hopper jumps in the swamp, the grass a soldier hides in, the leaves of the lumberjacks' tree.
static int IsLeafy(int kind, int k, const OamEnt *o, int size) {
  if (size == 8 && !(o->flags & 1) && o->charnum >= 0xc8 && o->charnum <= 0xca && (o->flags & 0xe) == 2) return 2;
  if (kind == kHd2dOwner_Ancilla) return ancilla_type[k] == 0x3f;
  if (kind == kHd2dOwner_Garnish) return k < 30 && garnish_type[k] == 22 && garnish_sprite[k] >= 1 && garnish_sprite[k] <= 4;
  if (kind != kHd2dOwner_Sprite) return 0;
  k &= 15;
  if (sprite_type[k] == 0x47 || sprite_type[k] == 0x49) return size == 16 && o->charnum == 0x20 && (o->flags & 0xe) == 2 ? 2 : 0;
  if (sprite_type[k] == 0xac) return 3;
  return sprite_type[k] == 0x3b && sprite_graphics[k] == 2 && sprite_subtype2[k] == 1;
}

// How far a crab lifts the stone (type 0x3e) or bush (0x17) it hides under, -1 if sprite k is no such crab.
static int CrabStoneHeight(int k) {
  static const uint8 kHeight[6] = { 0, 3, 5, 6, 6, 6 };
  if ((sprite_type[k] != 0x3e && sprite_type[k] != 0x17) || sprite_state[k] < 9 || sprite_ai_state[k] != 0)
    return -1;
  return sprite_graphics[k] < 6 ? kHeight[sprite_graphics[k]] : 6;
}

// Boulders start above the 2D picture, but within the 3D one. They fall in from the sky there.
static uint8 g_ball_start[16];
static bool g_ball_new[16];

void Hd2d_BoulderStarts(int k) { g_ball_start[k] = byte_7E0FFE, g_ball_new[k] = true; }

static float BallDrop(int k) {
  enum { kFrames = 20, kDrop = 7 };
  if (!g_ball_new[k]) return 0;
  const uint8 age = byte_7E0FFE - g_ball_start[k];  // the game counts it up for the next boulder
  if (age >= kFrames) g_ball_new[k] = false;
  return age < kFrames ? (kFrames - age) * kDrop : 0;
}

// Looks for a piece of the floor that lies on the layer which the game moves.
static bool FindFloor(Hd2dScene *s) {
  static uint32_t version;
  static bool found;
  if (s->num_rooms == 0 || s->rooms[0].number != RoomHere()) return false;
  if (version == s->map_version) return found;
  version = s->map_version, found = false;
  const int cx = ((link_x_coord & 511) >> 8) * 32, cy = ((link_y_coord & 511) >> 8) * 32;  // in the quarter he is in
  for (int y = cy + 1; y < cy + 26 && !found; y++)
    for (int x = cx + 1; x < cx + 26 && !found; x++) {
      found = true;
      for (int k = 0; k < 36 && found; k++) {  // a pattern of 4 x 4 cells and what is around it
        const int i = (y - 1 + k / 6) * 64 + x - 1 + k % 6;
        found = IsBlank(dung_bg2[i]) && !IsBlank(dung_bg1[i]) && (k % 6 < 4 || dung_bg1[i] == dung_bg1[i - 4]) && (k < 24 || dung_bg1[i] == dung_bg1[i - 256]);
      }
      if (found) s->floor_u = (s->rooms[0].x + x) * 8, s->floor_v = (s->rooms[0].y + y) * 8;
    }
  return found;
}

// A piece of a whirl in the water: before a Zora or their king comes up and after he is gone, and those that lead to
// other lakes. Returns its radius and the middle of the whole whirl.
static float WhirlPiece(int k, const OamEnt *o, float wx, float wy, float *x, float *y) {
  if (sprite_state[k] != 9) return 0;
  const int type = sprite_type[k], c = o->charnum;
  *x = wx + 8, *y = wy + 8;
  if (type == 0xba) return 8;
  if ((type != 0x55 && type != 0x56 && type != 0x52) || !(o->flags & 1)) return 0;
  if (c == 0x88) return 8;
  if (type != 0x52) return c == 0xa8 ? (*x = wx + 4, *y = wy + 4, 4) : 0;
  if (c != 0xc4 && c != 0xc6 && c != 0xe4 && c != 0xe6) return 0;
  *x = (sprite_x_lo[k] | sprite_x_hi[k] << 8) + 8, *y = (sprite_y_lo[k] | sprite_y_hi[k] << 8) + (sprite_graphics[k] == 3 ? 5 : 9);
  return 16;
}

// Adds the sprites that the game has just drawn. `only`: just this one, -1 for all but those in the mask `without`.
static float FloatMax(float a, float b) { return a > b ? a : b; }

// The king of the helmasaurs is drawn from above. Each of his feet stands at its own place, and his tail swings
// around over the floor: each of its pieces floats above its own place on the ground.
// piece: which one of his, x, y: where it is drawn. Returns the figure it belongs to (0: the body), -1: not he.
static int KingPiece(int k, const OamEnt *o, int piece, float x, float y, float *foot_x, float *foot_y, float *base_y, float *cover_y) {
  if (sprite_type[k] != 0x92 || sign8(sprite_C[k]) || sprite_state[k] == 0) return -1;
  const float px = (sprite_x_lo[k] | sprite_x_hi[k] << 8) + 8, py = (sprite_y_lo[k] | sprite_y_hi[k] << 8) - sprite_z[k] + 1, body = py + 42;
  *foot_x = px, *foot_y = *base_y = body;
  const int tail = overlord_gen2[3] + piece;
  if (tail < 16) {
    int row = ((int)py & 511) >> 3, col = ((int)px & 511) >> 3;  // as far as the wall in the north
    while (row > 0 && dung_bg2_attr_table[row * 64 + col] != 1 && dung_bg2_attr_table[row * 64 + col] != 4) row--;
    const float wall = ((int)py & ~511) + row * 8 + 10, tip = IntMax(48 - IntMax(overlord_gen1[7] - 0x30, 0) / 2, 4);  // when he strikes it comes down
    const float high = tip + (66 - tip) * tail / 15;  // from there up to his back
    *foot_x = x + 8, *foot_y = FloatMax(y + 16 + high, wall);
    // It comes out from below his back, but a blow goes over him. Each piece covers the one behind it, the tip is on top.
    *base_y = *foot_y, *cover_y = y + 16 > py - 20 ? FloatMax(*foot_y, body) + 1 + (15 - tail) : body - 18 + (15 - tail);
    return 1 + tail;
  }
  if (o->charnum >= 0xa2 && o->charnum <= 0xa8) {
    const bool right = o->flags & 0x40, front = o->charnum >= 0xa6;
    *foot_y = y + (o->charnum == 0xa2 || o->charnum == 0xa6 ? 32 : 16);
    *base_y = *foot_y < body ? *foot_y : body - 0.1f;  // what is drawn of the body lies over them
    return 17 + right + front * 2;
  }
  return 0;
}

#define moldorm_x_hi ((uint8*)(g_ram+0x1FC80))
#define moldorm_y_hi ((uint8*)(g_ram+0x1FD80))
#define moldorm_x_hi_ ((uint8*)(g_ram+0x1FC80))
// Trinexx is one big picture: the shell, which lies on a background layer (see AddShell), the feet and the tail behind
// it, the heads and their necks in front. All stand where the feet are. What reaches further south stands there.
static bool HasShell(void) { return player_is_indoors && sprite_type[0] == 0xcb && sprite_state[0] != 0 && !overlord_x_hi[0]; }
static float ShellX(void) { return (sprite_A[0] | sprite_B[0] << 8) + 8; }
static float ShellY(void) { return (sprite_C[0] | sprite_G[0] << 8) + 34; }

// i: its place in the list of the game, the rest as in KingPiece. Returns a number of its own for each part.
static int TrinexxPiece(int k, int i, int piece, float x, float y, float *foot_x, float *foot_y, float *base_y, float *cover_y) {
  const int type = sprite_type[k];
  const float mx = (sprite_x_lo[k] | sprite_x_hi[k] << 8) + 8, my = sprite_y_lo[k] | sprite_y_hi[k] << 8;
  if (type == 0xcb && sprite_state[k] != 0 && overlord_x_hi[0]) {  // without the shell it is a snake, each link creeps at its own place
    static const uint8 kDelay[24] = { 8, 12, 16, 24, 32, 40, 48, 52, 56, 60, 64, 68, 72, 76, 80, 84, 88, 92, 96, 100, 104, 108, 112, 116 };  // as in Sprite_TrinexxD_Draw
    const int link = piece < 4 ? 0 : piece < 7 ? piece - 3 : piece < 19 ? 4 + (piece - 7) / 4 : piece - 12;
    *foot_x = mx, *foot_y = my + 20;
    if (link > 0 && link <= 24) {
      const int j = (sprite_subtype2[k] - kDelay[link - 1]) & 0x7f;
      *foot_x = (moldorm_x_lo[j] | moldorm_x_hi[j] << 8) + 8, *foot_y = (moldorm_y_lo[j] | moldorm_y_hi[j] << 8) + (link >= 4 && link <= 6 ? 20 : 16);
    }
    *base_y = *foot_y;
    return 1 + link;
  }
  if (!HasShell() || (type != 0xcb && type != 0xcc && type != 0xcd) || (type != 0xcb && sprite_E[k])) return -1;
  const float px = ShellX(), body = ShellY();
  *foot_x = px, *foot_y = *base_y = body;
  if (type == 0xcb && i >= 91) {
    *cover_y = body - (i >= 124 ? 3 : 5);
    return i >= 124 ? 1 : 2;
  }
  const bool head = piece < (type == 0xcb ? 4 : 5);
  const float own_x = head ? mx : x + 8, own_y = type == 0xcb ? head ? my + 22 : y + 16 : (head ? my + 24 : y + 16) + 12;
  const float t = own_y > body ? own_y < body + 16 ? (own_y - body) / 16 : 1 : 0;
  *foot_x = px + (own_x - px) * t, *foot_y = *base_y = FloatMax(own_y, body);
  *cover_y = *foot_y + (type == 0xcb ? 2 : 4);
  return head ? 3 : 4 + piece;
}

// The shell of trinexx: its tiles become parts of the figure.
static void AddShell(Hd2dScene *s) {
  if (!HasShell() || !(g_zenv.ppu->screenEnabled[0] & 1)) return;
  const float px = ShellX(), body = ShellY();
  for (int i = 0; i < 64 * 64 && s->num_parts < kHd2dMaxParts; i++) {
    int x = i & 63, y = i >> 6, map = s->cover_map_addr + ((y & 31) << 5) + (x & 31);
    if (x >= 32) map += s->cover_wide ? 0x400 : 0;
    if (y >= 32) map += !s->cover_high ? 0 : s->cover_wide ? 0x800 : 0x400;
    const uint16 t = g_zenv.vram[map & 0x7fff];
    if (IsBlank(t) || !(t & 0x2000)) continue;
    const int dx = ((x * 8 - s->cover_x - (int)px + 256) & 511) - 256, dy = ((y * 8 - s->cover_y - (int)body + 384) & 511) - 384;  // from its feet
    if (dx < -64 || dx >= 64 || dy < -112 || dy >= 16) continue;
    Hd2dPart *p = &s->parts[s->num_parts++];
    memset(p, 0, sizeof(*p));
    p->x = (int)px + dx, p->y = (int)body + dy, p->size = 8;
    p->foot_x = px, p->foot_y = p->base_y = p->cover_y = body, p->level_x = px, p->level_y = body, p->wide = true;
    p->addr = s->cover_tile_addr + (t & 0x300) * 16, p->tile = t & 0xff, p->palette = t >> 10 & 7;
    p->flip_x = t & 0x4000, p->flip_y = t & 0x8000;
    p->order = 127, p->stone = -1, p->figure = kHd2dOwner_Sprite * 32 + (99 << 20);
  }
}

// Finds the crystal and makes its tiles the parts of a figure that stands on its lower tip.
static void AddCrystal(Hd2dScene *s) {
  const Ppu *ppu = g_zenv.ppu;
  s->crystal = false;
  if (!InCrystalScene()) return;
  s->cover_on = s->cover_behind = false;
  if (!(ppu->screenEnabled[1] & 1)) return;
  int at = -1;
  for (int i = 0; i < 64 * 64 && at < 0; i++) {
    const int map = s->cover_map_addr + (i >> 6 & 31) * 32 + (i & 31) + (i & 32 ? s->cover_wide ? 0x400 : 0 : 0) + (i >> 11 ? !s->cover_high ? 0 : s->cover_wide ? 0x800 : 0x400 : 0);
    if ((g_zenv.vram[map & 0x7fff] & 0x3ff) == 0x380) at = i;
  }
  if (at < 0) return;
  // Where it is in the picture of the game, half of it may be outside.
  const int x = (((at & 63) * 8 - ppu->bgLayer[0].hScroll + 128) & 511) - 128, y = (((at >> 6) * 8 - ppu->bgLayer[0].vScroll + 128) & 511) - 128;
  s->crystal = true, s->crystal_x = x + (int16)BG2HOFS_copy2, s->crystal_y = y + (int16)BG2VOFS_copy2;
  const float foot = s->crystal_x + 32, base = s->crystal_y + 64;
  for (int i = 0; i < s->num_parts; i++) {
    Hd2dPart *p = &s->parts[i];
    if (p->figure < 0 || p->figure / 32 % 8 != kHd2dOwner_Sprite || sprite_type[p->figure & 15] != 0xab) continue;
    p->foot_x = foot, p->foot_y = p->base_y = base, p->cover_y = base + 1, p->wide = true;
  }
  for (int i = 0; i < 64 && s->num_parts < kHd2dMaxParts; i++) {
    Hd2dPart *p = &s->parts[s->num_parts++];
    memset(p, 0, sizeof(*p));
    p->x = s->crystal_x + (i & 7) * 8, p->y = s->crystal_y + (i >> 3) * 8, p->size = 8;
    p->foot_x = foot, p->foot_y = p->base_y = p->cover_y = base, p->level_x = -1, p->wide = true;
    p->addr = s->cover_tile_addr + 0x3000, p->tile = kHd2dCrystalTile(i & 7, i >> 3), p->palette = 7;
    p->order = 127, p->stone = -1, p->figure = kHd2dOwner_Sprite * 32 + (98 << 20);
  }
}

static void AddLight(Hd2dScene *s, float x, float y, float height, float reach, uint32 colour, float power, bool flickers) {
  if (s->num_lights == kHd2dMaxLights || reach <= 0) return;
  s->lights[s->num_lights++] = (Hd2dLight){ x, y, height, reach, (colour >> 16) / 255.0f * power, (colour >> 8 & 255) / 255.0f * power, (colour & 255) / 255.0f * power, flickers };
}
enum { kLight_Fire = 0xffa040, kLight_Blast = 0xffc070, kLight_Ice = 0x60b0ff, kLight_Bolt = 0xa0c8ff, kLight_Fairy = 0xffb0d8, kLight_Red = 0xff5040, kLight_Magic = 0x80a0ff };

static void SetKey(Hd2dScene *s, int i, float x, float y, float height, float reach, uint32 colour, float power, bool jumps) {
  s->spell.keys[i] = (Hd2dKey){ true, jumps, x, y, height, reach, (colour >> 16) / 255.0f * power, (colour >> 8 & 255) / 255.0f * power, (colour & 255) / 255.0f * power };
}

static void LightOfSprite(Hd2dScene *s, int k) {
  if (sprite_state[k] == 7) {  // it burns: the flames flare up and die down at the end
    const float left = sprite_delay_main[k] / 44.0f;
    AddLight(s, (sprite_x_lo[k] | sprite_x_hi[k] << 8) + 8, (sprite_y_lo[k] | sprite_y_hi[k] << 8) + 12, IntMin(sprite_z[k], 64) + 12, 136, 0xff8028, 3.0f * (left < 1 ? left : 1), true);
    return;
  }
  if (sprite_state[k] != 9) return;
  const float x = (sprite_x_lo[k] | sprite_x_hi[k] << 8) + 8, y = (sprite_y_lo[k] | sprite_y_hi[k] << 8) + 12, z = sprite_z[k] + 8;
  switch (sprite_type[k]) {
  case 0x7e: case 0x7f: {  // the fire is not where the sprite is, but turns around it
    const float a = (sprite_A[k] | sprite_B[k] << 8) * 3.14159265f / 256;
    for (int i = 1; i <= 2; i++) AddLight(s, x + sinf(a) * 28 * i, y + cosf(a) * 28 * i, 8, 80, kLight_Fire, 1.0f, true);
    break;
  }
  case 0x70: case 0x80: case 0x87: AddLight(s, x, y, z, 74, kLight_Fire, 0.9f, true); break;
  // What enemies shoot. These sprites are other things too, a number of theirs says which.
  case 0x55: if (sprite_E[k]) AddLight(s, x - 4, y - 6, z, 96, 0xff7058, 2.0f, true); break;       // fireball of zoras, sand plants, medusas, Blind
  case 0x61: if (sprite_C[k] == 1) AddLight(s, x - 4, y - 6, z, 96, 0xff7058, 1.8f, false); break;  // beam of a beamos
  case 0x95: case 0x96: case 0x97: case 0x98: if (sprite_A[k]) AddLight(s, x - 4, y - 6, z, 96, 0xff7058, 1.8f, false); break;
  case 0xc9: if (sprite_anim_clock[k] >= 3) AddLight(s, x, y, z, 80, kLight_Fire, 0.9f, true); break;  // the bats of fire around Ganon
  case 0x9b: if (sprite_C[k]) AddLight(s, x, y - 4, z, 70, kLight_Magic, 0.9f, true); break;          // wizzrobe
  case 0xce: if (sprite_A[k] & 0x80) AddLight(s, x - 4, y - 6, z, 100, 0xff7058, 1.9f, false); break;
  case 0x5b: case 0x5c: case 0x15: case 0x82: case 0x77: AddLight(s, x, y, z, 52, kLight_Magic, 0.65f, true); break;
  case 0x7b: AddLight(s, x, y, z, 84, kLight_Magic, 1.0f, true); break;
  case 0xbf: AddLight(s, x, y, z, 110, kLight_Bolt, 1.1f, true); break;
  case 0x89: AddLight(s, x, y, z, 80, kLight_Red, 1.4f, false); break;
  case 0x4a: if (sprite_C[k] == 2) AddLight(s, x, y, z + 10, 170, kLight_Blast, 2.8f * (sprite_delay_aux1[k] < 20 ? sprite_delay_aux1[k] / 20.0f : 1), true); break;  // a bomb thrown by an enemy
  case 0xe3: AddLight(s, x, y, z, 46, kLight_Fairy, 0.55f, false); break;
  case 0xc8: AddLight(s, x, y, z + 6, 96, kLight_Fairy, 0.6f, false); break;
  }
}

static void SpriteLight(Hd2dScene *s, int k, bool here) {
  if (!Hd2d_Shows(kHd2dFx_Lamps)) return;
  const int first = s->num_lights;
  LightOfSprite(s, k);
  for (int i = first; i < s->num_lights; i++) s->lights[i].below = here && player_is_indoors && sprite_floor[k];
  for (int i = first; i < s->num_lights && here; i++) s->lights[i].owner = k + 1;
}

// What enemies shoot, for its trail and for what flies when it hits something.
static void AddFoes(Hd2dScene *s) {
  static int16 begun[17];
  static uint8 old[17], count[17];
  Hd2dWeapons *w = &s->weapons;
  for (int k = 0; k < 16; k++) {
    int kind = kHd2dFoe_None;
    uint32 colour = 0xff7058;
    if (sprite_state[k] == 9 && Hd2d_Shows(kHd2dFx_Weapons)) switch (sprite_type[k]) {
    case 0x55: if (sprite_E[k]) kind = kHd2dFoe_Fire; break;
    case 0x70: case 0x87: kind = kHd2dFoe_Fire; break;
    case 0x61: if (sprite_C[k] == 1) kind = kHd2dFoe_Magic; break;
    case 0x95: case 0x96: case 0x97: case 0x98: if (sprite_A[k]) kind = kHd2dFoe_Magic; break;
    case 0xce: if (sprite_A[k] & 0x80) kind = kHd2dFoe_Magic; break;
    case 0x89: kind = kHd2dFoe_Magic; break;
    case 0x9b: if (sprite_C[k]) kind = kHd2dFoe_Magic, colour = kLight_Magic; break;
    case 0x7b: kind = kHd2dFoe_Magic, colour = kLight_Magic; break;
    case 0xbf: kind = kHd2dFoe_Magic, colour = kLight_Bolt; break;
    case 0x4a: if (sprite_C[k] == 2) kind = kHd2dFoe_Blast; break;
    }
    const float x = (sprite_x_lo[k] | sprite_x_hi[k] << 8) + 8, y = (sprite_y_lo[k] | sprite_y_hi[k] << 8) + 12, z = (sprite_z[k] < 0x80 ? sprite_z[k] : 0) + 8;
    w->foes[k].kind = kind, w->foes[k].x = x, w->foes[k].y = y, w->foes[k].z = z, w->foes[k].colour = colour;
    w->hits[k].x = x, w->hits[k].y = y, w->hits[k].z = z + 2;
  }
  // The spark of a blow against a shield or a wall. Only the lower half of its place is kept, it is close to Link.
  w->hits[16].x = link_x_coord + (int8)(repulsespark_x_lo - link_x_coord) + 4, w->hits[16].y = link_y_coord + (int8)(repulsespark_y_lo - link_y_coord) + 14, w->hits[16].z = 10;
  for (int k = 0; k < 17; k++) {
    const uint8 now = k == 16 ? repulsespark_timer : sprite_state[k] >= 9 || sprite_state[k] == 6 ? sprite_hit_timer[k] : 0;
    if (now > old[k] + (k < 16 ? 8 : 0) && submodule_index == 0) count[k]++, begun[k] = frame_counter;
    old[k] = now, w->hits[k].count = count[k];
    const int past = (uint8)(frame_counter - begun[k]);
    if (count[k] && past < 9 && now && Hd2d_Shows(kHd2dFx_Sword)) AddLight(s, w->hits[k].x, w->hits[k].y, w->hits[k].z, k == 16 ? 80 : 100, k == 16 ? 0xffe0a0 : w->colour, (k == 16 ? 1.6f : 2.0f) * (1 - past / 9.0f), false);
  }
}

// Fire, bombs and magic of Link, and the flames that enemies leave behind.
// Bombs, the shots of both rods and the magic of the sword: a real light with real shadows for the three most important ones.
// Those that get none are left to AddLights. Returns which have one.
#define blade_arr ((uint8*)(g_ram+0x15800))
#define blade_far (*(uint8*)(g_ram+0x15808))
#define blade_mid_x (*(uint16*)(g_ram+0x1580E))
#define blade_mid_y (*(uint16*)(g_ram+0x15810))
static int AddWeapons(Hd2dScene *s) {
  static int held[3];  // ancilla and kind + 1; it keeps its light until it is over
  static const uint8 kBlast[11] = { 0, 62, 100, 96, 86, 74, 62, 48, 34, 20, 8 };
  static const uint32 kBlade[5] = { 0xc0d8ff, 0xc0d8ff, 0x70a8ff, 0xff9050, 0xffd860 };
  Hd2dWeapons *w = &s->weapons;
  int lit = 0;
  w->colour = kBlade[link_sword_type <= 4 ? link_sword_type : 0];
  w->charged = link_sword_type <= 2 ? 0x78acff : w->colour;
  w->mid_x = blade_mid_x, w->mid_y = blade_mid_y + 10;
  for (int k = 0; k < 10; k++) {
    float x = (int16)Ancilla_GetX(k) + 6, y = (int16)Ancilla_GetY(k) + 14, z = 8;
    const int step = ancilla_item_to_link[k];
    int kind = kHd2dShot_None;
    switch (ancilla_type[k]) {
    case 0x07: case 0x3a:  // there the coordinates are those of its middle
      if (step >= 1 && step <= 10) kind = ancilla_type[k] == 7 ? kHd2dShot_Bomb : kHd2dShot_BigBomb;
      x -= 6, y -= 8, z = ancilla_z[k] < 0x80 ? ancilla_z[k] + 8 : 8;
      break;
    case 0x02: kind = ancilla_step[k] ? kHd2dShot_FireHit : kHd2dShot_Fire; break;
    case 0x0b: kind = kHd2dShot_Ice; break;
    case 0x11: kind = kHd2dShot_IceHit; break;
    case 0x0c: kind = kHd2dShot_Beam, x += 2; break;
    case 0x04: kind = kHd2dShot_BeamHit, x += 2; break;
    case 0x01: kind = kHd2dShot_Somaria, x += 2; break;
    case 0x2d: case 0x2e: kind = kHd2dShot_Bursts; x -= 6, y -= 8; break;
    case 0x06: case 0x1b: kind = kHd2dShot_Clink; x -= 4; break;
    case 0x09: kind = link_item_bow & 4 ? kHd2dShot_Silver : kHd2dShot_Arrow, x -= 3; break;
    case 0x0a: kind = link_item_bow & 4 ? kHd2dShot_SilverHit : kHd2dShot_ArrowHit; break;
    case 0x1a: kind = kHd2dShot_Powder; break;
    case 0x16: if (link_item_in_hand & 2) kind = kHd2dShot_Hammer, x -= 2; break;
    case 0x31: case 0x2b:
      if (ancilla_type[k] == 0x31 || !ancilla_L[k]) {
        const AncillaRadialProjection p = Ancilla_GetRadialProjection(blade_arr[0], blade_far);
        kind = ancilla_type[k] == 0x31 ? kHd2dShot_Byrna : kHd2dShot_Spin, x = blade_mid_x + (p.r6 ? -p.r4 : p.r4), y = blade_mid_y + (p.r2 ? -p.r0 : p.r0) + 10, z = 10;
      }
      break;
    }
    const bool sword = kind == kHd2dShot_Beam || kind == kHd2dShot_BeamHit || kind == kHd2dShot_Clink || kind == kHd2dShot_Spin;
    if (!Hd2d_Shows(sword ? kHd2dFx_Sword : kHd2dFx_Weapons)) kind = kHd2dShot_None;
    w->shots[k].kind = kind, w->shots[k].x = x, w->shots[k].y = y, w->shots[k].z = z;
  }
  const bool sword = Hd2d_Shows(kHd2dFx_Sword);
  if (sword && button_b_frames == 9 && link_spin_attack_step_counter > 4 && link_sword_type >= 1 && link_sword_type <= 4) {
    static const int8 kTipX[4] = { 8, 8, -9, 24 }, kTipY[4] = { 2, 35, 22, 22 };
    const int d = link_direction_facing >> 1 & 3;
    w->charge = IntMin(link_spin_attack_step_counter, 48) / 48.0f;
    w->x = link_x_coord + kTipX[d], w->y = link_y_coord + kTipY[d], w->z = 9;
  }
  // The blade itself, while Link strikes.
  // Only in the steps in which the blow really hits, and never further than it does.
  if (sword && button_b_frames >= 3 && button_b_frames <= 6 && link_sword_type >= 1 && link_sword_type <= 4 && player_oam_x_offset != 0x80) {
    // Its very tip in each step of the blow, measured in the picture of the game. y is a row of the picture, not of the ground.
    static const int8 kTip[2][4][8][2] = {{  // the first sword is shorter
      { { 22, 6 }, { 17, -1 }, { 13, -5 }, { 9, -9 }, { 2, -12 }, { -4, -7 }, { -9, 1 }, { -10, 8 } },
      { { -5, 20 }, { -1, 25 }, { 3, 28 }, { 6, 32 }, { 12, 35 }, { 18, 30 }, { 23, 25 }, { 25, 20 } },
      { { -1, 1 }, { -6, 5 }, { -9, 8 }, { -14, 10 }, { -17, 16 }, { -13, 22 }, { -8, 28 }, { 1, 30 } },
      { { 16, 1 }, { 21, 5 }, { 24, 8 }, { 29, 10 }, { 32, 16 }, { 28, 22 }, { 23, 28 }, { 14, 30 } },
    }, {
      { { 24, 5 }, { 22, -5 }, { 18, -13 }, { 13, -15 }, { 3, -21 }, { -8, -13 }, { -14, -5 }, { -14, 6 } },
      { { -7, 21 }, { -6, 29 }, { -1, 34 }, { 3, 36 }, { 12, 42 }, { 21, 34 }, { 28, 31 }, { 29, 22 } },
      { { -2, -1 }, { -11, -1 }, { -15, 4 }, { -18, 7 }, { -24, 15 }, { -17, 25 }, { -12, 33 }, { -2, 34 } },
      { { 17, -1 }, { 26, -1 }, { 30, 4 }, { 33, 7 }, { 39, 15 }, { 32, 25 }, { 27, 33 }, { 17, 34 } },
    }};
    const int8 *tip = kTip[link_sword_type > 1][link_direction_facing >> 1 & 3][button_b_frames - 1];
    SpriteHitBox hb;
    Player_SetupActionHitBox(&hb);
    if (hb.r8_xhi != 0x80) {
      const int left = (int16)(hb.r0_xlo | hb.r8_xhi << 8), top = (int16)(hb.r1_ylo | hb.r9_yhi << 8);
      const int x = IntMin(IntMax((int16)(link_x_coord + tip[0]), left), left + hb.r2);
      const int y = IntMin(IntMax((int16)(link_y_coord + tip[1]), top), top + hb.r3);
      w->shots[10].kind = kHd2dShot_Slash, w->shots[10].x = x + 0.5f, w->shots[10].y = y + 0.5f, w->shots[10].z = 0;
    }
  }
  if (s->spell.kind) { held[0] = held[1] = held[2] = 0; return 0; }
  for (int n = 0; n < 3; n++) {
    const int k = held[n] % 16;
    if (held[n] && w->shots[k].kind * 16 + k != held[n]) held[n] = 0;
  }
  static const uint8 kFirst[11] = { kHd2dShot_BigBomb, kHd2dShot_Bomb, kHd2dShot_Fire, kHd2dShot_Ice, kHd2dShot_Beam, kHd2dShot_Silver, kHd2dShot_FireHit, kHd2dShot_IceHit, kHd2dShot_BeamHit, kHd2dShot_Somaria, kHd2dShot_Bursts };
  for (int f = 0; f < 11; f++)
    for (int k = 0; k < 10; k++) {
      const int kind = w->shots[k].kind, id = kind * 16 + k;
      if (kind != kFirst[f]) continue;
      int n = 0;
      while (n < 3 && held[n] != id) n++;
      if (n == 3) for (n = 0; n < 3 && held[n]; n++) {}
      if (n == 3) continue;
      held[n] = id, lit |= 1 << k;
      const float x = w->shots[k].x, y = w->shots[k].y, z = w->shots[k].z;
      const int step = IntMin(ancilla_item_to_link[k], 10);
      const float left = ancilla_timer[k] / 31.0f;
      switch (kind) {
      case kHd2dShot_Bomb: case kHd2dShot_BigBomb: {  // white, yellow, orange, at last a dull red
        const bool big = kind == kHd2dShot_BigBomb;
        const uint32 colour = step <= 2 ? 0xffd890 : 0xff0000 | (uint32)(170 - 11 * step) << 8 | (uint32)(80 - 7 * step);
        SetKey(s, n, x, y, z + 14 + step * 2, big ? 420 : 270, colour, (big ? 3.7f : 3.4f) * kBlast[step] / 100, true);
        break;
      }
      case kHd2dShot_Fire: SetKey(s, n, x, y, z + 8, 200, 0xff8430, 2.3f, true); break;
      case kHd2dShot_FireHit: SetKey(s, n, x, y, z + 12, 220, 0xff7828, 3.0f * left, true); break;
      case kHd2dShot_Ice: SetKey(s, n, x, y, z + 8, 190, 0x58a4ff, 2.0f, true); break;
      case kHd2dShot_IceHit: SetKey(s, n, x, y, z + 12, 210, 0x80c0ff, ancilla_item_to_link[k] ? 1.4f : 2.6f, true); break;
      case kHd2dShot_Beam: SetKey(s, n, x, y, z + 8, 180, w->colour, 1.9f, true); break;
      case kHd2dShot_Silver: SetKey(s, n, x, y, z + 8, 150, 0xc0d8ff, 1.5f, true); break;
      case kHd2dShot_Somaria: SetKey(s, n, x, y, z + 8, 160, 0xff4838, 1.8f, true); break;
      case kHd2dShot_Bursts: SetKey(s, n, x, y, z + 10, 190, 0xff5038, 2.6f, true); break;
      case kHd2dShot_BeamHit: SetKey(s, n, x, y, z + 12, 190, w->colour, 2.6f * IntMin(ancilla_timer[k], 7) / 7, true); break;
      }
    }
  for (int k = 0; k < 10; k++)
    if (w->shots[k].kind == kHd2dShot_Byrna) { SetKey(s, 3, w->shots[k].x, w->shots[k].y, 16, 190, 0x80a0ff, 1.9f, true); return lit | 1 << k; }
  for (int k = 0; k < 10; k++)
    if (w->shots[k].kind == kHd2dShot_Spin) { SetKey(s, 3, w->shots[k].x, w->shots[k].y, 16, 210, w->charged, 2.4f, true); return lit; }
  if (w->charge > 0) SetKey(s, 3, w->x, w->y, 15, 90 + 70 * w->charge, w->charged, w->charge < 1 ? 0.4f + 1.5f * w->charge * w->charge : 2.3f + 0.3f * sinf(frame_counter * 0.35f), false);
  return lit;
}

// The strongest two lights of enemies near Link throw real shadows, too, where his own weapons leave room.
static void AddFoeKeys(Hd2dScene *s) {
  static int held[2];
  if (s->spell.kind || !Hd2d_Shows(kHd2dFx_Lamps)) { held[0] = held[1] = 0; return; }
  float worth[kHd2dMaxLights];
  for (int i = 0; i < s->num_lights; i++) {
    const Hd2dLight *l = &s->lights[i];
    const float dx = l->x - (link_x_coord + 8), dy = l->y - (link_y_coord + 16), most = l->r > l->b ? l->r : l->b;
    worth[i] = l->owner && most >= 0.85f ? most * l->reach - 0.35f * sqrtf(dx * dx + dy * dy) : 0;
    if (l->owner && (l->owner == held[0] || l->owner == held[1]) && worth[i] > 0) worth[i] += 60;  // the shadows do not jump to and fro
  }
  held[0] = held[1] = 0;
  for (int n = 0, slot = 0; n < 2; n++) {
    while (slot < kHd2dKeys && s->spell.keys[slot].on) slot++;
    int best = -1;
    for (int i = 0; i < s->num_lights; i++) if (worth[i] > 10 && (best < 0 || worth[i] > worth[best])) best = i;
    if (slot == kHd2dKeys || best < 0) return;
    const Hd2dLight l = s->lights[best];
    s->spell.keys[slot] = (Hd2dKey){ true, true, l.x, l.y, l.height + 8, l.reach * 1.7f, l.r * 1.15f, l.g * 1.15f, l.b * 1.15f };
    held[n] = l.owner, worth[best] = 0, s->lights[best].r = s->lights[best].g = s->lights[best].b = 0;
  }
}

// The three pendants shine in their colours while they give the sword free, and light the trees around.
static void AddPendants(Hd2dScene *s) {
  static const uint32 kColour[3] = { 0xff3028, 0x3868ff, 0x30ff50 };
  memset(s->pendants, 0, sizeof(s->pendants));
  if (!s->grove || !Hd2d_Shows(kHd2dFx_Magic)) return;
  for (int k = 0; k < 16; k++) {
    if (sprite_state[k] != 9 || sprite_type[k] != 0x62 || sprite_subtype2[k] != 3) continue;
    const int i = (int8)sprite_x_vel[k] < 0 ? 0 : (int8)sprite_x_vel[k] > 0 ? 1 : 2, left = sprite_delay_main[k];
    float power = sprite_ai_state[k] == 0 ? (228 - left) / 110.0f : sprite_ai_state[k] == 1 ? 1.0f + 0.16f * sinf(frame_counter * 0.22f + i * 2) : 1.3f;
    if (power > 1 && sprite_ai_state[k] == 0) power = 1;
    s->pendants[i].power = power, s->pendants[i].x = (int16)(sprite_x_lo[k] | sprite_x_hi[k] << 8) + 8, s->pendants[i].y = (int16)(sprite_y_lo[k] | sprite_y_hi[k] << 8) + 8;
    if (0) AddLight(s, s->pendants[i].x, s->pendants[i].y + 6, 22, 120, kColour[i], 2.0f * power, false);  // three with shadows cost too much
    else if (!s->spell.keys[i].on) SetKey(s, i, s->pendants[i].x, s->pendants[i].y + 6, 24, 130, kColour[i], 1.7f * power, false);
  }
}

static void AddLights(Hd2dScene *s) {
  const int lit = AddWeapons(s);
  AddFoes(s);
  AddPendants(s);
  const bool lamps = Hd2d_Shows(kHd2dFx_Lamps);
  if (g_hd2d_drama.dying > 0 && lamps) AddLight(s, g_hd2d_drama.x, g_hd2d_drama.y + 8, 16, 210, kLight_Blast, g_hd2d_drama.dying * (1.0f + 0.5f * sinf(frame_counter * 0.7f)), true);
  static const uint8 kBlast[11] = { 0, 70, 100, 100, 95, 85, 72, 58, 44, 28, 12 };  // how strong a bomb shines, step by step
  for (int k = 0; k < 10; k++) {
    const float x = (int16)Ancilla_GetX(k) + 8, y = (int16)Ancilla_GetY(k) + 12, z = (ancilla_z[k] < 0x80 ? ancilla_z[k] : 0) + 8;
    const int step = ancilla_item_to_link[k];
    const int type = ancilla_type[k];  // the lamp and the fires of the story are no weapons
    if (lit >> k & 1 || !Hd2d_Shows(type == 0x0c ? kHd2dFx_Sword : type == 0x2f || type == 0x32 || type == 0x34 ? kHd2dFx_Lamps : kHd2dFx_Weapons)) continue;
    switch (ancilla_type[k]) {
    case 0x01: AddLight(s, x, y, z, 60, kLight_Red, 0.8f, true); break;
    case 0x02: AddLight(s, x - 2, y - 2, z, 92, kLight_Fire, 1.4f, true); break;
    case 0x0b: AddLight(s, x - 2, y - 2, z, 76, kLight_Ice, 1.0f, true); break;
    case 0x11: AddLight(s, x - 2, y - 2, z, 60, kLight_Ice, 0.8f, true); break;
    case 0x2c: AddLight(s, x - 8, y - 6, z, 58, kLight_Red, 0.7f, true); break;  // the block of Somaria
    case 0x1a: AddLight(s, x, y, z, 60, 0xd0f080, 0.8f, true); break;
    case 0x05: if (ancilla_G[k]) AddLight(s, x, y, z, 56, 0xff9060, 0.7f, true); break;
    case 0x0c: AddLight(s, x, y, z, 64, kLight_Magic, 0.8f, true); break;
    case 0x2f: AddLight(s, x - 4, y - 2, z, 70, kLight_Fire, 1.0f, true); break;
    case 0x30: case 0x31: AddLight(s, link_x_coord + 8, link_y_coord + 22, 12, 72, kLight_Magic, 0.7f, true); break;
    case 0x32: AddLight(s, x, y, z, 80, kLight_Blast, 1.0f, true); break;
    case 0x34: AddLight(s, 168, 222, 14, 150, kLight_Fire, 1.1f, true); break;
    case 0x07:  // there the coordinates are those of its middle
      if (step >= 1 && step <= 10) AddLight(s, x - 8, y - 8, z + 4, 130, kLight_Blast, kBlast[step] / 48.0f, false);
      break;
    case 0x3a:
      if (step >= 1 && step <= 10) AddLight(s, x - 8, y - 8, z + 6, 190, kLight_Blast, kBlast[step] / 45.0f, false);
      break;
    }
  }
  for (int k = 0; k < 30 && lamps; k++) {
    const int t = garnish_type[k];
    const bool ray = (t == 4 || t == 0x0f || t == 2) && k % 5 == 0;  // each ray leaves many of them
    if (t != 1 && t != 9 && t != 0x0c && t != 0x0e && t != 0x10 && t != 0x11 && !ray) continue;
    const int before = s->num_lights;
    AddLight(s, (int16)(garnish_x_lo[k] | garnish_x_hi[k] << 8) + 8, (int16)(garnish_y_lo[k] | garnish_y_hi[k] << 8) - 16 + 12, 8, t == 0x0c || t == 0x0e ? 84 : 56, t == 9 ? kLight_Bolt : t == 0x0c ? kLight_Ice : ray ? kLight_Red : kLight_Fire, t == 0x0c || t == 0x0e ? 0.95f : 0.5f, true);
    if (s->num_lights > before && (t == 0x0c || t == 0x0e)) s->lights[before].owner = 100 + k;
  }
  AddFoeKeys(s);
}

// Boomerangs and arrows leave dark copies of themselves behind, which fade.
enum { kShades = 13 };
static struct { int count; Hd2dPart parts[12]; } g_shades[kShades];  // the last frames, the newest first

// Sparks, stars and magic, by the kind of the thing: what shines itself throws no shadow.
static bool IsLight(int spell) {
  switch (spell) {
  case 0x01: case 0x02: case 0x04: case 0x06: case 0x0b: case 0x0c: case 0x0d: case 0x11: case 0x13: case 0x16: case 0x18: case 0x1a: case 0x1b: case 0x26:
  case 0x2a: case 0x2b: case 0x2f: case 0x30: case 0x31: case 0x32: case 0x34: case 0x3b: case 0x3c: return true;
  }
  return false;
}

static bool AnyShade(void) {
  for (int i = 0; i < kShades; i++) if (g_shades[i].count) return true;
  return false;
}

// Enemies that came along out of the last area. The game draws them with the tiles of the new one, whatever these show.
static struct {
  uint16 mask;
  uint8 type[16];
  uint16 home[16], x[16], y[16];
  uint16 chars[0x1000], cgram[256];
} g_old;

static bool IsOld(int k) {
  const int dx = (int16)(Sprite_GetX(k) - g_old.x[k]), dy = (int16)(Sprite_GetY(k) - g_old.y[k]);
  return sprite_state[k] && sprite_type[k] == g_old.type[k] && dx * dx + dy * dy < 48 * 48;
}
static void NoteOld(uint16 mask) {
  g_old.mask = mask;
  for (int k = 0; k < 16; k++) g_old.type[k] = sprite_type[k], g_old.x[k] = Sprite_GetX(k), g_old.y[k] = Sprite_GetY(k);
}

// The king and the arms on the wall behind him. The game only draws them once they reach its picture, but the view here goes further.
static void AddThrone(Hd2dScene *s, int first) {
  // As in Attract_ThroneRoom, the arms first
  static const struct { uint8 x, y, tile, flags; } kPieces[10] = {
    { 104, 32, 0x0c, 0x31 }, { 120, 32, 0x0e, 0x31 }, { 136, 32, 0x0c, 0x71 }, { 104, 48, 0x2c, 0x31 }, { 120, 48, 0x2e, 0x31 }, { 136, 48, 0x2c, 0x71 },
    { 96, 104, 0x2a, 0x7b }, { 80, 104, 0x2a, 0x3b }, { 96, 88, 0x0a, 0x7b }, { 80, 88, 0x0a, 0x3b },
  };
  const Ppu *ppu = g_zenv.ppu;
  const int sx = (int16)BG2HOFS_copy2, room_y = (int16)BG2VOFS_copy2 - (int16)BG2VOFS_copy;
  for (int i = 0; i < 10 && s->num_parts < kHd2dMaxParts; i++) {
    const bool king = i >= 6;
    const float base = room_y + 1 + (king ? 120 : 64);
    s->parts[s->num_parts++] = (Hd2dPart){
      .x = kPieces[i].x + sx, .y = kPieces[i].y + room_y + 1, .size = 16, .base_y = base, .foot_x = sx + (king ? 96 : 128), .foot_y = base,
      .level_x = -1, .level_y = link_y_coord + 23, .cover_y = base + 5,  // he sits on his throne, the cloth hangs before the door
      .addr = kPieces[i].flags & 1 ? ppu->objTileAdr2 : ppu->objTileAdr1, .tile = kPieces[i].tile, .palette = 8 + (kPieces[i].flags >> 1 & 7),
      .flip_x = kPieces[i].flags & 0x40, .order = 64 + i, .figure = (first * 8 + kHd2dOwner_Story) * 32 + (king ? 6 : 0), .stone = -1 };
  }
}

static void CaptureSprites(Hd2dScene *s, int only, int without) {
  for (int k = 0; k < 16; k++)
    if (only >= 0 ? k == only : !(without >> k & 1)) SpriteLight(s, k, only < 0);
  const Ppu *ppu = g_zenv.ppu;
  int sx = (int16)BG2HOFS_copy2, sy = (int16)BG2VOFS_copy2;  // above the topmost rooms it is negative
  int right = 256 + ppu->extraLeftRight;
  const int first = s->num_parts;
  struct { float top, bottom, left, right, shadow; bool any; } box[7][32];
  memset(box, 0, sizeof(box));
  int stone_of[16], crab[16], crown = -1;
  int piece_of[128], pieces[16] = { 0 };
  for (int i = 0; i < 128; i++) piece_of[i] = g_owner[i].kind == kHd2dOwner_Sprite ? pieces[g_owner[i].index & 15]++ : 0;
  struct { float bottom, left, right; } balls[16][kWormBalls];
  for (int k = 0; k < 16; k++)
    for (int j = 0; j < kWormBalls; j++) balls[k][j].bottom = balls[k][j].right = -1e9f, balls[k][j].left = 1e9f;
  for (int k = 0; k < 16; k++) {
    stone_of[k] = crab[k] = -1;
    if ((only >= 0 ? k != only : without >> k & 1) || s->num_stones == kHd2dMaxStones) continue;
    if (sprite_type[k] == 0x3b && sprite_graphics[k] == 2 && sprite_state[k] == 9 && !sprite_subtype2[k] && !player_is_indoors && s->num_parts + 16 <= kHd2dMaxParts) {
      // The same tiles as in DashTreeTop_Draw, but always all of them, also those above the 2D picture.
      static const uint8 kTiles[16] = { 0, 2, 2, 0, 0x20, 0x22, 0x22, 0x20, 4, 6, 6, 4, 0x24, 0x26, 0x26, 0x24 };
      crown = k;
      s->crown.on = true, s->crown.x = sprite_x_lo[k] | sprite_x_hi[k] << 8, s->crown.y = (sprite_y_lo[k] | sprite_y_hi[k] << 8) + 21, s->crown.up = sprite_z[k];
      for (int i = 0; i < 16; i++)
        s->parts[s->num_parts++] = (Hd2dPart){ .addr = ppu->objTileAdr2, .tile = kTiles[i], .palette = 8, .size = 16, .flip_x = (i & 3) > 1, .level_x = -1, .order = 0, .figure = -1, .stone = kHd2dCrown, .stone_x = (i & 3) * 16, .stone_y = (i >> 2) * 16 };
      continue;
    }
    int size = LooseStoneSize(k);
    float x = sprite_x_lo[k] | sprite_x_hi[k] << 8, y = sprite_y_lo[k] | sprite_y_hi[k] << 8;
    crab[k] = CrabStoneHeight(k);
    const bool head = sprite_type[k] == 0x57 && sprite_state[k] == 9;
    const bool ball = sprite_type[k] == 0xc2 && sprite_state[k] == 9;
    const bool spikes = sprite_type[k] == 0x8a && sprite_state[k] == 9;
    const bool bumper = sprite_type[k] == 0x93 && sprite_state[k] == 9;
    const bool altar = sprite_type[k] == 0x73 && sprite_E[k] == 2 && sprite_state[k] == 9;
    const bool mantle = sprite_type[k] == 0xee && sprite_state[k] == 9;
    stone_of[k] = size || crab[k] >= 0 || head || ball || spikes || bumper || altar || mantle ? s->num_stones++ : -1;
    if (ball) {
      s->stones[stone_of[k]] = (Hd2dStone){ .x = x + 8, .y = y + 20, .height = sprite_z[k] + BallDrop(k), .size = 4, .ball = true };
    } else if (altar) {
      s->stones[stone_of[k]] = (Hd2dStone){ .x = x, .y = y, .size = 4, .altar = true };
    } else if (mantle) {
      s->stones[stone_of[k]] = (Hd2dStone){ .x = x, .y = y, .size = 4, .mantle = true };
    } else if (bumper) {
      s->stones[stone_of[k]] = (Hd2dStone){ .x = x - 8, .y = y - 8, .size = 4, .bumper = true };
    } else if (spikes) {
      s->stones[stone_of[k]] = (Hd2dStone){ .x = x, .y = y, .size = 2, .spikes = true };
    } else if (head) {
      s->stones[stone_of[k]] = (Hd2dStone){ .x = x - 8, .y = y - 8, .size = 4, .head = true };
    } else if (crab[k] >= 0) {
      s->stones[stone_of[k]] = (Hd2dStone){ x + 8, y + 8, crab[k] * 1.4f + sprite_z[k], 2, sprite_type[k] == 0x17, 6 };
    } else if (size) {
      // In Link's hands (z = 16) it has to rest on them and leave his face free.
      s->stones[stone_of[k]] = (Hd2dStone){ x + 8, y + (size == 4 ? 7 : 13), sprite_z[k] * (size == 4 ? 1.28f : 1.09f), size, sprite_C[k] == 2 || sprite_C[k] == 4, size * 4 + 6 };
      s->stones[stone_of[k]].neck = sprite_C[k] == 2 && !is_in_dark_world;  // the dark world has skulls instead, see Sprite_EC_ThrownItem
      s->stones[stone_of[k]].pot = size == 2 && player_is_indoors, s->stones[stone_of[k]].sign = sprite_C[k] == 0 && !player_is_indoors;
    }
  }

  if (only < 0 && player_is_indoors && is_in_dark_world && s->num_stones < kHd2dMaxStones && s->num_parts < kHd2dMaxParts) {
    // The skull as Sprite_EC_ThrownItem draws it, for the ones that still lie on the floor.
    s->stones[s->num_stones] = (Hd2dStone){ .size = 2, .skulls = true };
    s->parts[s->num_parts++] = (Hd2dPart){ .x = s->view_x, .y = s->view_y, .addr = ppu->objTileAdr1, .tile = 0x44, .palette = 14, .size = 16, .level_x = -1, .figure = -1, .stone = s->num_stones++ };
  }

  const bool scrolls = only < 0 && (s->crossing || (main_module_index == 7 && (submodule_index == 1 || submodule_index == 2)));
  for (int pass = 0; pass < 2; pass++) {
    for (int k = 0; k < 16 && pass; k++)
      if (stone_of[k] >= 0 && (s->stones[stone_of[k]].head || s->stones[stone_of[k]].mantle) && box[kHd2dOwner_Sprite][k].any)
        s->stones[stone_of[k]].x = box[kHd2dOwner_Sprite][k].left, s->stones[stone_of[k]].y = box[kHd2dOwner_Sprite][k].top;
    for (int i = 0; i < 128; i++) {
      const bool caped = g_cape_first >= 0 && i >= g_cape_first && i < g_cape_first + kLinkPieces && g_owner[i].kind == kHd2dOwner_Link;
      const OamEnt *o = caped ? &g_cape_oam[i - g_cape_first] : &oam_buf[i];
      const bool is_sprite = g_owner[i].kind == kHd2dOwner_Sprite;
      if (only >= 0 ? !is_sprite || g_owner[i].index != only : is_sprite && without >> g_owner[i].index & 1) continue;
      if (is_sprite && crown == (g_owner[i].index & 15)) continue;
      if (g_in_story && attract_sequence_kept == 2 && g_owner[i].kind == kHd2dOwner_Story) continue;  // see AddThrone
      if (s->num_parts == kHd2dMaxParts) break;
      if (o->y == 0xf0) {
        // The line of unused pieces. But it is also where Link's head is when he has just
        // come in from the north; the original does not show that line.
        int above = (int16)(link_y_coord - sy), beside = (o->x | ((caped ? g_cape_ext[i - g_cape_first] : bytewise_extended_oam[i]) & 1) << 8) - (int16)(link_x_coord - sx);
        const bool out_there = scrolls && (g_owner[i].kind == kHd2dOwner_Link || g_owner[i].kind == kHd2dOwner_Follower) && (int8)(0xf0 - above) >= -26 && (int8)(0xf0 - above) <= 10;
        if (!out_there && (g_owner[i].kind != kHd2dOwner_Link || above < -18 || above > -14 || beside < -4 || beside > 4))
          continue;
      }
      Owner ow = g_owner[i];
      if (ow.kind == kHd2dOwner_Sprite && sprite_type[ow.index & 15] == 0x37 && (o->flags == 1 || (main_module_index == 24 && o->y >= 144 && o->y < 184))) continue;  // unseen pieces hide the bat as soon as it is in the hole
      if (main_module_index == 18 && !(ppu->screenEnabled[0] & 2) && ow.kind != kHd2dOwner_None && ow.kind != kHd2dOwner_Link) continue;  // he is alone
      const bool letters = main_module_index == 18 && ow.kind == kHd2dOwner_None && submodule_index < 10;
      if (main_module_index == 18 && ow.kind == kHd2dOwner_None && !letters) ow = (Owner){ kHd2dOwner_Link, 0 };  // the fairy that brings him back
      // The glitter of the red boomerang and of silver arrows: they have a dark trail here.
      if (ow.kind == kHd2dOwner_Ancilla && ancilla_type[ow.index] == 0x3c && button_b_frames < 9 && AnyShade()) continue;
      // The glitter of a blow (0x26) and of the spin (0x2a, 0x2b): our own smear and whirl stand in for it.
      if (ow.kind == kHd2dOwner_Ancilla && (ancilla_type[ow.index] == 0x26 || ancilla_type[ow.index] == 0x2a || ancilla_type[ow.index] == 0x2b) && Hd2d_Shows(kHd2dFx_Sword)) continue;
      const bool hook = ow.kind == kHd2dOwner_Ancilla && ancilla_type[ow.index] == 0x1f;
      if (ow.kind == kHd2dOwner_Ancilla && IsHeldByLink(ow.index)) ow = (Owner){ kHd2dOwner_Link, 0 };
      int ext = caped ? g_cape_ext[i - g_cape_first] : bytewise_extended_oam[i];
      int size = ext & 2 ? 16 : 8;
      int x = o->x | (ext & 1) << 8, y = o->y;
      if (x >= right) x -= 512;
      // Pieces of Link that reach over the upper border must not end up at the lower one.
      if (y > 0xf0 || (y > 0x80 && ow.kind == kHd2dOwner_Link && (int16)(link_y_coord - sy) < 32)) y -= 256;
      // On the way into the next area or room the game's own picture leaves him behind for a moment, and what is out of it has
      // only the lower half of its place. The view here is wider and still shows him: his pieces are where he is.
      if (scrolls && (ow.kind == kHd2dOwner_Link || ow.kind == kHd2dOwner_Follower)) {
        const int lx = (int16)(link_x_coord - sx), ly = (int16)(link_y_coord - sy);
        x = lx + (int8)(o->x - lx), y = ly + (int8)(o->y - ly);
      } else if (x <= -size - ppu->extraLeftRight)
        continue;
      float wx = x + sx, wy = y + sy + 1;  // sprites show up one line lower than their y
      // While the earth quakes the game draws them where the ground is seen then, but not Link.
      if (ow.kind == kHd2dOwner_Sprite || ow.kind == kHd2dOwner_Ancilla) wx += (int16)bg1_x_offset, wy += (int16)bg1_y_offset;
      int stone = ow.kind == kHd2dOwner_Sprite ? stone_of[ow.index & 15] : -1;
      int legs = stone >= 0 && crab[ow.index & 15] >= 0 && o->charnum != (sprite_type[ow.index & 15] == 0x17 ? 0x46 : 0x44) ? crab[ow.index & 15] : -1;
      if (legs >= 0) stone = -1;
      const bool painted = ow.kind == kHd2dOwner_Sprite && IsPaintedShadow(ow.index & 15, o);
      bool shadow = IsShadow(o) || painted || (stone >= 0 && o->charnum == 0x6c);
      const int worm = ow.kind == kHd2dOwner_Sprite ? WormBall(ow.index & 15, piece_of[i]) : -1;
      float whirl_x = 0, whirl_y = 0;
      const float whirl = ow.kind == kHd2dOwner_Sprite ? WhirlPiece(ow.index & 15, o, wx, wy, &whirl_x, &whirl_y) : 0;
      if (pass == 0) {
        if (ow.kind == kHd2dOwner_None || whirl) continue;
        if (worm > 0 || (worm == 0 && piece_of[i] >= 2)) {  // the first two are the eyes
          float *b = &balls[ow.index & 15][worm].bottom, *l = &balls[ow.index & 15][worm].left, *rt = &balls[ow.index & 15][worm].right;
          if (wy + size > *b) *b = wy + size;
          if (wx < *l) *l = wx;
          if (wx + size > *rt) *rt = wx + size;
        }
        if (shadow) {
          // The blob reaches a little further south than the feet; crabs stand in front of their stone.
          box[ow.kind][ow.index & 31].shadow = wy + (size == 8 ? 4 : ow.kind == kHd2dOwner_Sprite && (crab[ow.index & 15] >= 0 || sprite_type[ow.index & 15] == 0x53) ? 12 : 6);
        } else {
          bool any = box[ow.kind][ow.index & 31].any;
          float *t = &box[ow.kind][ow.index & 31].top;
          if (!any || wy < t[0]) t[0] = wy;
          if (!any || wy + size > t[1]) t[1] = wy + size;
          if (!any || wx < t[2]) t[2] = wx;
          if (!any || wx + size > t[3]) t[3] = wx + size;
          box[ow.kind][ow.index & 31].any = true;
        }
        continue;
      }
      if (shadow)
        continue;
      if (whirl) {
        s->parts[s->num_parts++] = (Hd2dPart){ .x = wx, .y = wy, .base_y = wy + size, .foot_x = whirl_x, .foot_y = whirl_y, .level_x = whirl_x, .level_y = whirl_y,
          .addr = o->flags & 1 ? ppu->objTileAdr2 : ppu->objTileAdr1, .tile = o->charnum, .palette = 8 + (o->flags >> 1 & 7), .size = size,
          .flip_x = o->flags & 0x40, .flip_y = o->flags & 0x80, .whirl_x = whirl_x, .whirl_y = whirl_y, .whirl = whirl, .order = i, .figure = -1, .stone = -1 };
        continue;
      }
      // The flat tuft around Link's feet: outdoors he wades through real blades.
      if (ow.kind == kHd2dOwner_Link && !player_is_indoors && draw_water_ripples_or_grass == 2 && o->charnum >= 0xc8 && o->charnum <= 0xca && (o->flags & 0xf) == 2)
        continue;
      float base = wy + size, foot = wx + size * 0.5f;
      bool in_air = false;
      if (ow.kind == kHd2dOwner_Link) {
        base = link_y_coord + 24, foot = link_x_coord + 8;
        in_air = g_jump.on && o->charnum != 0x28 && o->charnum != 0x38;  // but the dark spot shows where he lands
        if (in_air) base -= g_jump_lift;
      } else if (ow.kind != kHd2dOwner_None) {
        int k = ow.index & 31;
        base = box[ow.kind][k].shadow != 0 ? box[ow.kind][k].shadow : box[ow.kind][k].bottom;
        if (ow.kind == kHd2dOwner_Sprite && box[ow.kind][k].shadow == 0) base += sprite_z[k & 15];
        foot = (box[ow.kind][k].left + box[ow.kind][k].right) * 0.5f;
      }
      if (ow.kind == kHd2dOwner_Ancilla && ancilla_type[ow.index] == 0x22) {
        // Straight up out of the chest in front of him, before its open lid.
        base = link_y_coord + 9;
      }
      const int spell = ow.kind == kHd2dOwner_Ancilla ? ancilla_type[ow.index] : 0;
      if (spell == 0x19) continue;  // see AddBombos
      int spell_part = 0, spark_x = -1, spark_y = 0;
      if (spell == 0x18) {  // the lightning hits Link. Then its balls fly around him, one behind the other
        base = ether_y3 + 5, foot = ether_x2;
        if (ancilla_step[ow.index] >= 2) {
          foot = wx + size * 0.5f, base = wy + size * 0.5f + 5;
          wy = base - size - 9, spell_part = 1 + i;
        }
      } else if (spell == 0x0c || spell == 0x31 || (spell == 0x2b && !ancilla_L[ow.index]) || spell == 0x04) {
        // Sparks in a ring: the beam of the sword and where it hits, the spin attack, the cane of Byrna.
        // The ring lies level at the height of the hand, so each spark flies above its own place on the ground.
        const int up = 8 + (spell == 0x31 ? IntMax((int16)link_z_coord, 0) : 0);
        spark_x = spell == 0x04 ? (ancilla_x_lo[ow.index] | ancilla_x_hi[ow.index] << 8) + 8 : swordbeam_x;
        spark_y = (spell == 0x04 ? (ancilla_y_lo[ow.index] | ancilla_y_hi[ow.index] << 8) + 8 : swordbeam_y) + up + 2;
        foot = wx + size * 0.5f, base = wy + size * 0.5f - 1 + up + 2;
        wy = base - up - size * 0.5f, spell_part = 1 + i;
      } else if (spell == 0x34) {  // the flames run over the ground into the mouth of the skull, there it bursts
        const bool flame = o->charnum == 0x8e || (o->charnum >= 0xa0 && o->charnum <= 0xa5);
        foot = flame ? wx + size * 0.5f : 160, base = flame ? wy + size : 200, spell_part = flame ? 1 + i : 0;
      }
      if (hook) {  // the hook and its chain fly at the height of Link's hand, each piece on its own
        foot = wx + size * 0.5f, base = wy + size * 0.5f + 12;
      }
      if (ow.kind == kHd2dOwner_Sprite && sprite_type[ow.index & 15] == 0x54) {  // rings, mounds and dust, each at its own place
        base = wy + size + IntMax(RingHeight(ow.index & 15, o->x + sx, o->y + sy), 0), foot = wx + size * 0.5f;
      }
      const bool on_ball = worm >= 0 && balls[ow.index & 15][worm].bottom > -1e8f;
      if (on_ball) base = balls[ow.index & 15][worm].bottom, foot = (balls[ow.index & 15][worm].left + balls[ow.index & 15][worm].right) * 0.5f;
      // The eyes sit around the head, as far to the north or south of its middle as they are drawn above or below it.
      if (on_ball && piece_of[i] < 2) base += wy + size * 0.5f - (base - (sprite_type[ow.index & 15] == 0x09 ? 16 : 8));
      float foot_y = base, king_x, king_y, king_base, king_cover = 0;
      int king = ow.kind == kHd2dOwner_Sprite ? KingPiece(ow.index & 15, o, piece_of[i], wx, wy, &king_x, &king_y, &king_base, &king_cover) : -1;
      if (king < 0 && ow.kind == kHd2dOwner_Sprite) king = TrinexxPiece(ow.index & 15, i, piece_of[i], wx, wy, &king_x, &king_y, &king_base, &king_cover);
      if (wy + size > base && !hook) base = wy + size;  // e.g. a sword swung towards the camera
      Hd2dPart *p = &s->parts[s->num_parts++];
      p->x = wx, p->y = wy, p->size = size, p->base_y = base, p->foot_x = foot, p->foot_y = foot_y;
      p->sheet = 0, p->flat = letters, p->in_air = in_air, p->below = PartBelow(ow.kind, ow.index), p->shade = 0, p->cover_y = king_cover, p->whirl = 0;
      p->level_x = hook ? link_x_coord + 8 : -1, p->level_y = link_y_coord + 23;
      if (on_ball) p->level_x = foot, p->level_y = balls[ow.index & 15][worm].bottom - (worm < 3 && sprite_type[ow.index & 15] == 0x09 ? 16 : 8);  // below its middle, the edge of the floor may be near
      p->addr = o->flags & 1 ? ppu->objTileAdr2 : ppu->objTileAdr1;
      p->old = ow.kind == kHd2dOwner_Sprite && (g_old.mask >> (ow.index & 15) & 1);
      p->tile = o->charnum;
      p->ring = false;
      if (size == 8 && !(o->flags & 1) && o->charnum >= 0xd8 && o->charnum <= 0xda) {  // its other half is its mirror image
        const OamEnt *half = o + (o->flags & 0x40 ? -1 : 1);
        const int away = (uint8)(half->x - o->x);
        p->ring = half >= oam_buf && half < oam_buf + 128 && half->charnum == o->charnum && half->y == o->y && ((half->flags ^ o->flags) & 0x40) && away == (o->flags & 0x40 ? 0xf8 : 8);
      }
      p->palette = 8 + (o->flags >> 1 & 7);
      p->flip_x = o->flags & 0x40, p->flip_y = o->flags & 0x80;
      p->order = i;
      p->figure = ow.kind == kHd2dOwner_None || (g_jump.on && ow.kind == kHd2dOwner_Link && !in_air) ? -1 : (first * 8 + ow.kind) * 32 + (ow.index & 31);
      if (spell == 0x34 && !spell_part) p->foot_y = p->base_y = p->cover_y = p->level_y = 222, p->level_x = 160;  // before the skull, not inside of it
      p->glows = spell == 0x34 || spell == 0x18 || spark_x >= 0;
      p->leafy = player_is_indoors ? 0 : IsLeafy(g_owner[i].kind, g_owner[i].index, o, size);
      p->spark = g_owner[i].kind == kHd2dOwner_Ancilla && IsLight(ancilla_type[g_owner[i].index]);  // also those that go with Link
      if (spark_x >= 0) p->level_x = spark_x, p->level_y = spark_y;
      if (spell == 0x18) p->level_x = ether_x2, p->level_y = ether_y3 + 4;  // they fly as high as Link stands, also beyond a cliff
      p->ghost = ow.kind == kHd2dOwner_Sprite && o->flags & 8 && (ppu->mathEnabled & 0x10) && (ppu->screenEnabled[1] & 2) && ppu->addSubscreen && !ppu->subtractColor && !ppu->halfColor;
      if (ow.kind == kHd2dOwner_Sprite && sprite_type[ow.index & 15] == 0xc1 && sprite_type[15] == 0xc1 && sprite_state[15] && sprite_A[15] == 1) {
        // Agahnim lifts Zelda up. From above she is below his face, from here she would hide it. The lightning around her belongs to her.
        const int zy = sprite_y_lo[15] | sprite_y_hi[15] << 8;
        const float low = sprite_z[15] * 0.75f;
        if (ow.index == 15) {
          p->y += floorf(low);
        } else if (o->charnum < 0x80 && wy > (sprite_y_lo[ow.index] | sprite_y_hi[ow.index] << 8) - 9 - 0.5f && (o->charnum & 0xf) != 0xe) {
          p->y += floorf(low), p->foot_x = (sprite_x_lo[15] | sprite_x_hi[15] << 8) + 8, p->foot_y = p->base_y = zy + 14, p->cover_y = zy + 40, p->figure += (1 + i) << 20, p->glows = true;
        }
      }
      if (g_in_story && attract_sequence_kept == 4 && (o->charnum <= 4 || (o->charnum == 0x6c && o->y >= 0x72 && o->y < 0x80))) {  // the maiden on the altar
        if (o->charnum == 0x6c) { s->num_parts--; continue; }
        p->figure = 31 << 20, p->y += floorf((112 - o->y) * 0.65f), p->foot_x = sx + 128, p->foot_y = p->base_y = sy + 126, p->cover_y = sy + 160, p->glows = true;
      }
      if (g_in_story && attract_sequence_kept == 4 && (o->charnum == 0xce || o->charnum == 0x26 || o->charnum == 0x36 || o->charnum == 0x20 || o->charnum == 0x22 || o->charnum == 0x24 || o->charnum == 0xc6))  // the light around her
        p->figure = 30 << 20, p->foot_x = sx + 128, p->foot_y = p->base_y = sy + 126, p->cover_y = sy + 161, p->glows = true;
      p->lies = spell == 0x1c;  // cracks in the ground
      if (spell_part) p->figure += spell_part << 20;
      if (worm > 0) p->figure += worm << 20;  // a figure of its own
      // The root of his tail is a part of the body as well. It is never seen, the tail lies over it.
      if (king == 0 && o->charnum == 0xac && overlord_gen2[3] < 13) { s->num_parts--; continue; }
      if (king >= 0) {
        p->foot_x = king_x, p->foot_y = king_y, p->base_y = king_base;
        p->level_x = (sprite_x_lo[ow.index & 15] | sprite_x_hi[ow.index & 15] << 8) + 8, p->level_y = (sprite_y_lo[ow.index & 15] | sprite_y_hi[ow.index & 15] << 8) + 30;
        p->figure += king << 20;
      }
      // The puffs hide the arrghus. Close to him they are a part of his picture, further out each floats above its own place.
      p->wide = king >= 0;
      if (ow.kind == kHd2dOwner_Sprite && (sprite_type[ow.index & 15] == 0x8c || sprite_type[ow.index & 15] == 0x8d)) {
        p->wide = true;
        int j = 15;
        while (j >= 0 && !(sprite_type[j] == 0x8c && sprite_state[j] == 9 && box[kHd2dOwner_Sprite][j].any)) j--;
        if (j >= 0 && sprite_type[ow.index & 15] == 0x8d) {
          const float mx = (box[kHd2dOwner_Sprite][j].left + box[kHd2dOwner_Sprite][j].right) * 0.5f, my = (sprite_y_lo[j] | sprite_y_hi[j] << 8) - 8;
          const float dx = wx + 8 - mx, dy = wy + 8 - my, far = sqrtf(dx * dx + dy * dy);
          const float t = far < 32 ? 0 : far > 72 ? 1 : (far - 32) / 40, his = box[kHd2dOwner_Sprite][j].shadow != 0 ? box[kHd2dOwner_Sprite][j].shadow : box[kHd2dOwner_Sprite][j].bottom + sprite_z[j];
          p->foot_x = mx + (foot - mx) * t, p->foot_y = his + (foot_y - his) * t, p->base_y = p->foot_y + 2 * (1 - t);
        }
      }
      if (player_is_indoors && ow.kind == kHd2dOwner_None && o->charnum == 12 && size == 16 && (index_of_changable_dungeon_objs[0] | index_of_changable_dungeon_objs[1]) && s->num_stones < kHd2dMaxStones) {
        stone = s->num_stones++, p->stone_x = p->stone_y = 0;
        s->stones[stone] = (Hd2dStone){ .x = wx, .y = wy, .size = 2, .block = true };
      }
      // The hanging is wider than the drawing of a stone, it lies where else the crown of a tree does: indoors there is none.
      p->stone = stone >= 0 && s->stones[stone].mantle ? kHd2dCrown : stone;
      p->hidden = 0;
      if (legs >= 0)  // the crab itself, below its stone
        p->hidden = size - legs - 2, p->base_y -= 3, p->y -= 3;
      if (stone >= 0 && ow.kind != kHd2dOwner_None) {
        p->stone_x = wx - box[ow.kind][ow.index & 31].left;
        p->stone_y = wy - box[ow.kind][ow.index & 31].top;
      }
    }
  }
  if (g_in_story && attract_sequence_kept == 2 && only < 0 && (attract_state_kept == 4 || attract_state_kept == 5 || attract_state_kept == 8)) AddThrone(s, first);
}

static void AddShades(Hd2dScene *s) {
  static uint8 last;
  static int place;
  const int here = player_is_indoors ? 0x10000 | RoomHere() : overworld_area_index;
  if ((main_module_index != 7 && main_module_index != 9 && main_module_index != 11) || submodule_index || here != place || !Hd2d_Shows(kHd2dFx_Weapons)) {
    memset(g_shades, 0, sizeof(g_shades)), place = here;
    if (submodule_index || !Hd2d_Shows(kHd2dFx_Weapons)) return;
  }
  if (last != frame_counter) {
    last = frame_counter;
    memmove(&g_shades[1], &g_shades[0], sizeof(g_shades[0]) * (kShades - 1)), g_shades[0].count = 0;
    for (int i = 0; i < s->num_parts && g_shades[0].count < 12; i++) {
      const Hd2dPart *p = &s->parts[i];
      if (p->figure < 0 || p->figure / 32 % 8 != kHd2dOwner_Ancilla) continue;
      const int k = p->figure & 31;
      if (k < 10 && ((ancilla_type[k] == 0x05 && ancilla_aux_timer[k]) || ancilla_type[k] == 0x09)) g_shades[0].parts[g_shades[0].count++] = *p;
    }
  }
  for (int age = 1; age < kShades; age++)
    for (int i = 0; i < g_shades[age].count && s->num_parts < kHd2dMaxParts; i++) {
      Hd2dPart *p = &s->parts[s->num_parts++];
      *p = g_shades[age].parts[i];
      p->figure = -1, p->order = 127, p->shade = 0.55f * (1 - (age - 1) / (float)(kShades - 1));
    }
}

// The fire of the Bombos medallion. The game draws all of it as one picture, here every column of fire and every
// explosion has its own place on the ground, so that the circle lies around Link and not upright behind him.
static void AddPiece(Hd2dScene *s, float x, float y, int tile, int flags, float foot_x, float foot_y, int order, int figure) {
  if (s->num_parts == kHd2dMaxParts || tile == 0xff) return;
  Hd2dPart *p = &s->parts[s->num_parts++];
  memset(p, 0, sizeof(*p));
  p->x = x, p->y = y, p->size = 16, p->foot_x = foot_x, p->foot_y = p->base_y = foot_y, p->level_x = -1;
  p->addr = flags & 1 ? g_zenv.ppu->objTileAdr2 : g_zenv.ppu->objTileAdr1, p->tile = tile, p->palette = 8 + (flags >> 1 & 7);
  p->flip_x = flags & 0x40, p->flip_y = flags & 0x80;
  p->order = order, p->stone = -1, p->figure = kHd2dOwner_Ancilla * 32 + figure, p->glows = true;
}

static void AddBombos(Hd2dScene *s) {
  // As in AncillaDraw_BombosFireColumn and AncillaDraw_BombosBlast.
  static const int8 kFireX[39] = { 0, -1, -1, 0, 0, -1, 0, 0, -1, 0, 0, -1, 0, 0, -1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -1, 1, -1, -1, 2, -1, -1 };
  static const int8 kFireY[39] = { 0, -1, -1, 0, -4, -1, 0, -8, -1, 0, -12, -1, 0, -16, -1, 0, -4, -20, 0, -8, -24, 0, -12, -28, 0, -16, -32, 0, -16, -32, -18, -34, -1, -35, -1, -1, -36, -1, -1 };
  static const uint8 kFireFlags[39] = { 0x3c, 0xff, 0xff, 0x3c, 0x3c, 0xff, 0x3c, 0x3c, 0xff, 0x7c, 0x7c, 0xff, 0x3c, 0x7c, 0xff, 0x3c, 0x3c, 0x3c, 0xbc, 0x3c, 0x3c, 0x7c, 0x3c, 0x3c, 0x3c, 0x3c, 0x7c, 0x3c, 0x3c, 0x3c, 0x3c, 0x3c, 0xff, 0x3c, 0xff, 0xff, 0x3c, 0xff, 0xff };
  static const uint8 kFireTile[39] = { 0x40, 0xff, 0xff, 0x42, 0x44, 0xff, 0x42, 0x44, 0xff, 0x42, 0x44, 0xff, 0x42, 0x44, 0xff, 0x40, 0x46, 0x44, 0x4a, 0x4a, 0x48, 0x4c, 0x4c, 0x4a, 0x4e, 0x4c, 0x4a, 0x4e, 0x6a, 0x4c, 0x4e, 0x68, 0xff, 0x6a, 0xff, 0xff, 0x4e, 0xff, 0xff };
  static const int8 kBlastAt[8] = { -8, -12, -16, -16, -17, -19, -19, -19 }, kBlastTo[8] = { 0, -4, 0, 0, 1, 3, 3, 3 };
  static const uint8 kBlastTile[8] = { 0x60, 0x62, 0x64, 0x66, 0x68, 0x68, 0x6a, 0x4e };
  int k = 9;
  while (k >= 0 && ancilla_type[k] != 0x19) k--;
  static int held[3] = { -1, -1, -1 };  // the explosions whose light throws shadows; each keeps it until it is over
  if (k < 0) { held[0] = held[1] = held[2] = -1; return; }
  Hd2dSpell *spell = &s->spell;
  spell->kind = kHd2dSpell_Fire, spell->phase = bombos_var4, spell->dark = 1;
  const float lx = link_x_coord + 8, ly = link_y_coord + 22;
  if (bombos_var4 != 2) {
    held[0] = held[1] = held[2] = -1;
    int young = -1, older = -1;
    for (int i = 0; i < 10; i++) {
      const int t = bombos_fire_step[i];
      if (t >= 13 || (bombos_var4 == 0 && i > ancilla_step[k])) continue;
      if (young < 0 || t < bombos_fire_step[young]) young = i;
      const float x = (int16)(bombos_x_lo[i] | bombos_x_hi[i] << 8), y = (int16)(bombos_y_lo[i] | bombos_y_hi[i] << 8) + 1;
      for (int j = 2; j >= 0; j--) AddPiece(s, x + kFireX[t * 3 + j], y + kFireY[t * 3 + j], kFireTile[t * 3 + j], kFireFlags[t * 3 + j], x + 8, y + 16, 40 + j, k + ((1 + i) << 20));
    }
    // One light runs with the head of the spiral and one follows it, so all shadows turn around with them. Above Link the
    // heat grows until everything bursts.
    for (int i = 0; i < 10; i++) {
      const int t = bombos_fire_step[i];
      if (t >= 13 || (bombos_var4 == 0 && i > ancilla_step[k])) continue;
      const float x = (int16)(bombos_x_lo[i] | bombos_x_hi[i] << 8) + 8, y = (int16)(bombos_y_lo[i] | bombos_y_hi[i] << 8) + 17;
      spell->fires[i].on = true, spell->fires[i].x = x, spell->fires[i].y = y;
      if (i & 1) AddLight(s, x, y, 12, 74, kLight_Fire, t < 10 ? 1.0f : (13 - t) * 0.3f, true);
      if (t >= 7 && (older < 0 || t < bombos_fire_step[older])) older = i;
    }
    if (bombos_var4 == 0 && young >= 0) SetKey(s, 0, spell->fires[young].x, spell->fires[young].y, 25, 320, 0xff7c28, 2.8f, false);
    if (older >= 0) SetKey(s, 1, spell->fires[older].x, spell->fires[older].y, 20, 240, 0xff5018, 1.9f, false);
    const float grown = bombos_var4 ? 1 : (bombos_arr7[0] - 16) / 112.0f;
    SetKey(s, 3, lx, ly, 60, 330, 0xff4818, 0.10f + 0.70f * grown * grown, false);
    return;
  }
  for (int i = 0; i < 3; i++) if (held[i] > ancilla_step[k] || (held[i] >= 0 && bombos_arr3[held[i]] >= 8)) held[i] = -1;
  // The explosions are spread over the picture. That of the 3D view shows more of the land.
  for (int i = 0; i <= ancilla_step[k] && i < 16; i++) {
    const int t = bombos_arr3[i];
    if (t >= 8) continue;
    int key = -1;
    for (int n = 0; n < 3; n++) if (held[n] == i) key = n;
    for (int n = 0; n < 3 && key < 0 && t <= 1; n++) if (held[n] < 0) held[n] = i, key = n;
    const float mx = (int16)BG2HOFS_copy2 + 128, my = (int16)BG2VOFS_copy2 + 112;
    const float x = floorf(mx + ((int16)bombos_x_coord[i] - mx) * 1.35f), y = floorf(my + ((int16)bombos_y_coord[i] - my) * 1.25f);
    // White at first, then yellow, orange and at last a dull red.
    const float part = (t * 4 + 3 - IntMin(bombos_arr4[i], 3)) / 32.0f, rise = part < 0.12f ? part / 0.12f : powf((1 - part) / 0.88f, 1.4f);
    const float g = part < 0.12f ? 0.80f : 0.60f - 0.36f * part, b = part < 0.12f ? 0.55f : 0.30f * (1 - part) * (1 - part) + 0.06f;
    const uint32 colour = 0xff0000 | (uint32)(g * 255) << 8 | (uint32)(b * 255);
    spell->fires[i].on = true, spell->fires[i].x = x, spell->fires[i].y = y + 8;
    if (key >= 0) SetKey(s, key, x, y + 8, 24 + 22 * part, 370, colour, 3.0f * rise, true);
    else AddLight(s, x, y + 8, 26, 150, colour, 2.0f * rise, false);
    for (int j = 0; j < (t ? 4 : 1); j++)
      AddPiece(s, x + (j & 1 ? kBlastTo[t] : kBlastAt[t]), y + (j & 2 ? kBlastTo[t] : kBlastAt[t]), kBlastTile[t], 0x3c | (j & 1) << 6 | (j & 2) << 6, x, y + 14, 40 + j, k + ((1 + i) << 20)), s->parts[s->num_parts - 1].cover_y = y + 40;  // no hedge cuts it
  }
}

// Lightning with its circle of balls, and the bolts that run through the ground. Their pieces tell where the light is.
static void AddSpellLights(Hd2dScene *s) {
  int k = 9;
  while (k >= 0 && ancilla_type[k] != 0x18 && ancilla_type[k] != 0x1c) k--;
  if (k < 0) return;
  Hd2dSpell *spell = &s->spell;
  const float lx = link_x_coord + 8, ly = link_y_coord + 22;
  const bool quake = ancilla_type[k] == 0x1c;
  spell->kind = quake ? kHd2dSpell_Quake : kHd2dSpell_Ice, spell->phase = quake ? ancilla_step[k] : ancilla_step[k] >= 2 ? 1 : 0, spell->dark = 1;
  if (!quake && ancilla_step[k] < 2) {  // the lightning comes down
    SetKey(s, 0, ether_x2, ether_y3, 58, 340, 0x90c0ff, 1.5f + 0.3f * sinf(frame_counter * 0.9f), false);
    return;
  }
  float far[3] = { 0, 0, 0 };
  int best[3] = { -1, -1, -1 }, balls = 0, first = -1;
  for (int i = 0; i < s->num_parts; i++) {
    const Hd2dPart *p = &s->parts[i];
    if (p->figure < 0 || p->figure / 32 % 8 != kHd2dOwner_Ancilla || (p->figure & 31) != k) continue;
    if (first < 0) first = i;
    balls++;
    if (!quake) continue;
    const float dx = p->x + p->size * 0.5f - lx, dy = p->y + p->size * 0.5f - ly, d = dx * dx + dy * dy;
    const int third = (int)((atan2f(dy, dx) + 3.1416f) / 2.0945f) % 3;  // the tip that has come furthest, in each third of the circle
    if (d > far[third]) far[third] = d, best[third] = i;
  }
  if (quake) {
    for (int n = 0; n < 3; n++)
      if (best[n] >= 0) SetKey(s, n, s->parts[best[n]].x + s->parts[best[n]].size * 0.5f, s->parts[best[n]].y + s->parts[best[n]].size * 0.5f, 20, 270, 0xffa850, 2.3f, false);
    SetKey(s, 3, lx, ly, 40, 240, 0xff8038, 0.45f + 0.15f * sinf(frame_counter * 0.5f), false);
    return;
  }
  // Two balls opposite of each other throw the shadows, the others only shine.
  int n = 0, seen = 0;
  for (int i = first; i >= 0 && i < s->num_parts; i++) {
    const Hd2dPart *p = &s->parts[i];
    if (p->figure < 0 || p->figure / 32 % 8 != kHd2dOwner_Ancilla || (p->figure & 31) != k) continue;
    if (seen == 0 || seen == balls / 2) SetKey(s, n++, p->foot_x, p->foot_y, 36, 290, 0x5a9cff, 1.7f, false);
    else if (balls <= 8 || !(seen & 1)) AddLight(s, p->foot_x, p->foot_y, 14, 70, kLight_Ice, 1.0f, true);
    seen++;
    if (seen <= kHd2dMaxFires) spell->fires[seen - 1].on = true, spell->fires[seen - 1].x = p->foot_x, spell->fires[seen - 1].y = p->foot_y;
  }
  SetKey(s, 3, lx, ly, 70, 300, 0x3060ff, 0.5f, false);
}

// ------------------------------------------------ beyond the 2D picture --
// The game draws nothing outside of its own picture, starts enemies 16 pixels outside of it and
// drops them 64 pixels outside. The 3D view sees further. What stands there is drawn here, one
// after the other, each on a copy of the game's memory with the 2D camera right above it. So
// the game does not notice, and its limit of 16 sprites does not matter. Enemies the game has
// not started yet stand still until they are as close as in the original.
enum { kHomes = 0x1000, kRam = 0x20000 };
static uint8 g_ram_copy[kRam];
static Owner g_owner_copy[128];
static bool g_far_on;
static Hd2dRect g_seen;

// The parts of the game's sprite tables an enemy keeps. Health and hits start anew, as in the original.
static const uint32 kKept[] = {
  0xd00, 0xd10, 0xd20, 0xd30, 0xd40, 0xd50, 0xd60, 0xd70, 0xd80, 0xd90, 0xda0, 0xdb0, 0xdc0, 0xde0, 0xdf0,
  0xe00, 0xe10, 0xe30, 0xe40, 0xe60, 0xe70, 0xe80, 0xe90, 0xeb0, 0xec0, 0xed0, 0xee0, 0xf10, 0xf20, 0xf50, 0xf60, 0xf70, 0xf80, 0xf90,
  0xb6b, 0xba0, 0xbb0, 0xbe0, 0xcaa, 0xcd2, 0x1f9c2, 0x1fa1c, 0x1fa2c, 0x1fa3c, 0x1fa4c,
};
typedef struct Left { int home; uint8 type, vars[countof(kKept)]; } Left;
static Left g_left[64];
static int g_num_left;

static Left *FindLeft(int home) {
  for (int i = 0; i < g_num_left; i++)
    if (g_left[i].home == home) return &g_left[i];
  return NULL;
}

static void PutBack(int k, const Left *l) {
  for (int i = 0; i < countof(kKept); i++) g_ram[kKept[i] + k] = l->vars[i];
}

void Hd2dFar_Forget(void) { g_num_left = 0, memset(g_ball_new, 0, sizeof(g_ball_new)); }

// What Link has left behind in the areas around him.
static struct { int count; Left left[countof(g_left)]; } g_left_there[128];

void Hd2dFar_ForgetAreas(void) {
  for (int i = 0; i < 128; i++)
    if ((i ^ overworld_screen_index) & 0x40 || !Seamless_Loaded(i & 63)) g_left_there[i].count = 0;
}

void Hd2dFar_KeepArea(int area) {
  for (int k = 0; k < 16; k++) Hd2dFar_Leave(k, sprite_N_word[k]);
  g_left_there[area & 127].count = g_num_left;
  memcpy(g_left_there[area & 127].left, g_left, sizeof(g_left));
}

void Hd2dFar_Where(int area, int home, int *x, int *y) {
  for (int i = 0; i < g_left_there[area & 127].count; i++) {
    const Left *l = &g_left_there[area & 127].left[i];
    if (l->home == home) *x = l->vars[1] | l->vars[3] << 8, *y = l->vars[0] | l->vars[2] << 8;
  }
}

void Hd2dFar_Drop(int area, int home) {
  Left *const left = g_left_there[area & 127].left;
  int *const count = &g_left_there[area & 127].count;
  for (int i = 0; i < *count; i++)
    if (left[i].home == home) left[i--] = left[--*count];
}

void Hd2dFar_EnterArea(int area) {
  g_num_left = g_left_there[area & 127].count;
  memcpy(g_left, g_left_there[area & 127].left, sizeof(g_left));
}

void Hd2dFar_SetView(const Hd2dRect *seen) {
  g_far_on = seen != NULL;
  if (seen) g_seen = *seen;
  else Hd2dFar_Forget();
}

// Inside, the parts of a room behind walls and closed doors stay dark, and so do the enemies there.
static bool RoomShows(const Hd2dScene *s, int x, int y) {
  static int16_t groups[3][64 * 64];
  static int version = -1;
  if (version != s->map_version) {
    static uint16 words[64 * 64];
    static uint8 attr[64 * 64];
    version = s->map_version;
    for (int k = 0; k < s->num_rooms; k++) {
      const Hd2dRoom *r = &s->rooms[k];
      for (int i = 0; i < 64; i++) memcpy(&words[i * 64], &s->words[(r->y + i) * s->w + r->x], 128), memcpy(&attr[i * 64], &s->attr[(r->y + i) * s->w + r->x], 64);
      Hd2dRoom_GroupMap(words, attr, r->low, groups[k]);
    }
  }
  for (int k = 0; k < s->num_rooms; k++) {
    const Hd2dRoom *r = &s->rooms[k];
    const int cx = ((x - s->x0) >> 3) - r->x, cy = ((y - s->y0) >> 3) - r->y;
    if (cx < 0 || cy < 0 || cx > 63 || cy > 63) continue;
    const int g = groups[k][cy * 64 + cx];
    if (g >= 0 && (g == r->group || g == r->group2)) return true;
  }
  return false;
}

static const Hd2dScene *g_shown;  // the scene of the last picture

static bool InArea(int k) {
  return (uint16)(Sprite_GetX(k) - sprcoll_x_base) < sprcoll_x_size && (uint16)(Sprite_GetY(k) - sprcoll_y_base) < sprcoll_y_size;
}

// The game lets sprites act up to 64 pixels outside of its picture. With the 3D view they act wherever they are seen.
bool Hd2dFar_Sees(int x, int y) {
  return g_far_on && g_shown && x >= g_seen.x0 - 24 && x <= g_seen.x1 + 8 && y >= g_seen.y0 - 24 && y <= g_seen.y1 + 8;
}

bool Hd2dFar_Moves(int k) {
  const int x = Sprite_GetX(k), y = Sprite_GetY(k);
  if (!g_far_on || !g_shown || x < g_seen.x0 - 24 || x > g_seen.x1 + 8 || y < g_seen.y0 - 24 || y > g_seen.y1 + 8) return false;
  if (!player_is_indoors) return Seamless_On() || InArea(k);  // without stops they walk on beyond their area
  return main_module_index == 7 && submodule_index == 0 && g_shown->indoors && g_shown->rooms[0].number == dungeon_room_index && RoomShows(g_shown, x + 8, y + 12);
}

void Hd2dFar_Leave(int k, int home) {
  if (!g_far_on || player_is_indoors || home >= kHomes || sprite_state[k] != 9 || !sprite_where_in_overworld[home] || !InArea(k)) return;
  Left *l = FindLeft(home);
  if (!l) {
    if (g_num_left == countof(g_left)) return;
    l = &g_left[g_num_left++];
  }
  l->home = home, l->type = sprite_type[k];
  for (int i = 0; i < countof(kKept); i++) l->vars[i] = g_ram[kKept[i] + k];
}

static bool IsClose(int x, int y) {
  x -= BG2HOFS_copy2, y -= BG2VOFS_copy2;
  return x >= -16 && x < 272 && y >= -16 && y < 272;
}

static bool g_waking;
bool Hd2dFar_Waits(int home) { return !g_waking && FindLeft(home); }

void Hd2dFar_WakeUp(void) {
  for (int i = 0; i < g_num_left; i++) {
    const Left *l = &g_left[i];
    if (!IsClose(l->vars[1] | l->vars[3] << 8, l->vars[0] | l->vars[2] << 8)) continue;
    g_waking = true;
    Overworld_LoadProximaSpriteIfAlive(l->home);  // tries again if there are 16 already
    g_waking = false;
  }
  if (!g_far_on || main_module_index != 9 || submodule_index != 0) return;
  // The ones that can be seen further away. The last places stay free for those close by.
  enum { kPlaces = 14, kFree = 4 };
  int used = 0;
  for (int k = 0; k < kPlaces; k++) used += sprite_state[k] != 0;
  for (int n = 0; n < kHomes && used < kPlaces - kFree; n++) {
    if (!sprite_where_in_overworld[n] || sprite_where_in_overworld[n] >= 0xf4 || (overworld_sprite_was_loaded[n >> 3] & 0x80 >> (n & 7))) continue;
    const Left *l = FindLeft(n);
    int x = ((n & 0xf) << 4 | (n >> 8 & 3) << 8) + (sprcoll_x_base & 0xff00), y = ((n & 0xf0) | (n >> 10) << 8) + (sprcoll_y_base & 0xff00);
    if (l) x = l->vars[1] | l->vars[3] << 8, y = l->vars[0] | l->vars[2] << 8;
    if (x < g_seen.x0 - 16 || x > g_seen.x1 || y < g_seen.y0 - 16 || y > g_seen.y1) continue;
    g_waking = true;
    Overworld_LoadProximaSpriteIfAlive(n);
    g_waking = false;
    used += (overworld_sprite_was_loaded[n >> 3] & 0x80 >> (n & 7)) != 0;
  }
}

bool Hd2dFar_MakeRoom(int last) {
  if (!g_far_on || player_is_indoors) return false;
  int best = -1, most = 0;
  for (int k = 0; k <= last; k++) {
    const int home = sprite_N_word[k];
    if (sprite_state[k] != 9 || home >= kHomes || !sprite_where_in_overworld[home] || !(overworld_sprite_was_loaded[home >> 3] & 0x80 >> (home & 7))) continue;
    const int x = Sprite_GetX(k) - BG2HOFS_copy2, y = Sprite_GetY(k) - BG2VOFS_copy2;
    const int out = IntMax(IntMax(-x, x - 256), IntMax(-y, y - 256));
    if (out > 48 && out > most) best = k, most = out;
  }
  if (best < 0) return false;
  Sprite_KillSelf(best);  // it stands still at its place until there is room again
  return true;
}

void Hd2dFar_Ready(int k) {
  if (player_is_indoors) return;
  Left *l = FindLeft(sprite_N_word[k]);
  if (!l) return;
  if (sprite_state[k] == 9 && sprite_type[k] == l->type) PutBack(k, l);
  *l = g_left[--g_num_left];
}

static void Look(int k) {  // the 2D camera right above sprite k
  BG2HOFS_copy2 = Sprite_GetX(k) - 120, BG2VOFS_copy2 = Sprite_GetY(k) - 112;
}

static void Run(int k) {
  Hd2d_BeginFrame();
  for (int i = 0; i < 128; i++) oam_buf[i].y = 0xf0;
  memset(bytewise_extended_oam, 0, 128);
  Oam_ResetRegionBases();
  cur_object_index = k;
  Look(k);
  Sprite_ExecuteSingle(k);
}

// Draws one that the game has not started.
static void DrawWaiting(Hd2dScene *s, int home) {
  const uint8 frame = frame_counter;
  memset(sprite_state, 0, 16);
  overworld_sprite_was_loaded[home >> 3] &= ~(0x80 >> (home & 7));
  g_waking = true;
  Overworld_LoadProximaSpriteIfAlive(home);
  g_waking = false;
  int k = 15;
  while (k >= 0 && !(sprite_state[k] && sprite_N_word[k] == home)) k--;
  if (k < 0) return;
  // The same chances each time, else it would change its looks with every picture.
  frame_counter = home * 37, byte_7E0FA1 = home * 11, submodule_index = 0, flag_unk1 = 0;
  const Left *l = FindLeft(home);
  Left keep;
  if (l) keep = *l, g_num_left = -g_num_left;  // out of sight while it is set up
  Run(k);
  if (l) g_num_left = -g_num_left;
  if (sprite_state[k] != 9) return;
  if (l) PutBack(k, &keep);
  else Run(k);  // the first step chooses the picture
  if (sprite_state[k] != 9) return;
  frame_counter = frame, flag_unk1 = 1;
  Run(k);
  Look(k);
  const uint16 old = g_old.mask;
  g_old.mask = 0;
  CaptureSprites(s, k, 0);
  g_old.mask = old;
}

static bool IsSeen(int x, int y) {
  return x > g_seen.x0 - 48 && x < g_seen.x1 + 32 && y > g_seen.y0 - 48 && y < g_seen.y1 + 48;
}

// Inside, all enemies of a room are there from the start. They only have not taken their first step yet.
static void DrawAsleep(Hd2dScene *s, int k) {
  const uint8 frame = frame_counter;
  frame_counter = k * 37, byte_7E0FA1 = k * 11, submodule_index = 0, flag_unk1 = 0;
  Run(k);
  if (sprite_state[k] != 9) return;
  Run(k);
  if (sprite_state[k] != 9) return;
  frame_counter = frame, flag_unk1 = 1;
  Run(k);
  Look(k);
  CaptureSprites(s, k, 0);
}

// Returns the sprites of the game it has drawn, one bit each.
static int CaptureFar(Hd2dScene *s) {
  if (!g_far_on) return 0;
  // On stairs and while falling the picture still shows the old room.
  if (player_is_indoors && (RoomHere() != s->rooms[0].number || (main_module_index == 7 && submodule_index > 2 && submodule_index != 5 && submodule_index != 15))) return 0;
  int done = 0;
  bool copied = false;
  for (int n = -16; n < (player_is_indoors ? 0 : kHomes); n++) {
    if (n < 0) {
      const int k = n + 16, x = Sprite_GetX(k) - BG2HOFS_copy2, y = Sprite_GetY(k) - sprite_z[k] - BG2VOFS_copy2;
      if (sprite_state[k] == 0 || sprite_state[k] == 10 || (x >= 16 && x <= 208 && y >= 32 && y <= 192) || !IsSeen(Sprite_GetX(k), Sprite_GetY(k))) continue;
      if (player_is_indoors && !RoomShows(s, Sprite_GetX(k) + 8, Sprite_GetY(k) + 12)) continue;
    } else {
      if (!sprite_where_in_overworld[n] || sprite_where_in_overworld[n] >= 0xf4 || (overworld_sprite_was_loaded[n >> 3] & 0x80 >> (n & 7))) continue;
      const Left *l = FindLeft(n);
      int x = ((n & 0xf) << 4 | (n >> 8 & 3) << 8) + (sprcoll_x_base & 0xff00), y = ((n & 0xf0) | (n >> 10) << 8) + (sprcoll_y_base & 0xff00);
      if (l) x = l->vars[1] | l->vars[3] << 8, y = l->vars[0] | l->vars[2] << 8;
      if (!IsSeen(x, y)) continue;
    }
    if (!copied) memcpy(g_ram_copy, g_ram, kRam), memcpy(g_owner_copy, g_owner, sizeof(g_owner));
    copied = true;
    const int before = s->num_parts;
    if (n >= 0) {
      DrawWaiting(s, n);
    } else if (sprite_state[n + 16] == 8 && player_is_indoors) {
      DrawAsleep(s, n + 16);
    } else if (sprite_state[n + 16] == 8) {
      const int home = sprite_N_word[n + 16];
      if (home < kHomes && sprite_where_in_overworld[home]) DrawWaiting(s, home);
    } else {
      flag_unk1 = 1;  // the game's own standstill: draw only
      Run(n + 16);
      Look(n + 16);
      CaptureSprites(s, n + 16, 0);
    }
    memcpy(g_ram, g_ram_copy, kRam), memcpy(g_owner, g_owner_copy, sizeof(g_owner));
    if (n < 0 && s->num_parts > before) done |= 1 << (n + 16);
  }
  return done;
}

// The tiles and colours the figures of an area would have if Link went there now. Some of the tiles stay from where he was before.
// The game already pretends to be there.
static Hd2dSheet g_sheets[8];
static int SheetOf(int area, const uint16 *cgram) {
  static struct { bool used; int area; uint32 from, time; } made[countof(g_sheets)];
  static uint16 vram[0x8000], before[128];
  static uint32 now;
  const uint32 from = sprite_gfx_subset_0 | sprite_gfx_subset_1 << 8 | sprite_gfx_subset_2 << 16 | (uint32)sprite_gfx_subset_3 << 24;
  int k = 0, oldest = 0;
  for (; k < countof(made) && !(made[k].used && made[k].area == area && made[k].from == from); k++)
    if (made[k].time < made[oldest].time) oldest = k;
  if (k == countof(made)) {
    k = oldest;
    memcpy(vram, g_zenv.vram, sizeof(vram));
    InitializeTilesets();
    memcpy(g_sheets[k].tiles, &g_zenv.vram[kHd2dSheetAddr], sizeof(g_sheets[k].tiles));
    memcpy(g_zenv.vram, vram, sizeof(vram));
    made[k].used = true, made[k].area = area, made[k].from = from;
  }
  made[k].time = ++now;
  memcpy(before, &aux_palette_buffer[128], sizeof(before));
  Overworld_LoadPalettes(kOverworldBgPalettes[area], overworld_sprite_palettes[area]);
  for (int i = 0; i < 128; i++) g_sheets[k].colours[i] = aux_palette_buffer[128 + i] != before[i] ? aux_palette_buffer[128 + i] : cgram[128 + i];
  return k + 1;
}

// The figures in the areas around: they stand still until Link comes over.
static void CaptureNeighbours(Hd2dScene *s) {
  static uint8 ram[kRam], there[kRam];
  static Left left[countof(g_left)];
  s->sheets = g_sheets;
  if (!g_far_on || !Seamless_On() || main_module_index == 20 || main_module_index == 26) return;
  const int here = overworld_screen_index & 63, num_left = g_num_left;
  bool any = false;
  for (int a = 0; a < 64; a++) {
    const int size = kOverworldMapIsSmall[a] ? 512 : 1024, x0 = (a & 7) * 512, y0 = (a >> 3) * 512;
    if (a == here || HeadOf(a) != a || g_seen.x1 + 32 < x0 || g_seen.y1 + 48 < y0 || g_seen.x0 - 48 > x0 + size || g_seen.y0 - 48 > y0 + size) continue;
    if (!any) memcpy(ram, g_ram, kRam), memcpy(left, g_left, sizeof(left)), memcpy(g_owner_copy, g_owner, sizeof(g_owner));
    any = true;
    const uint8 *dead = Seamless_Loaded(a);
    Seamless_Pretend(a);
    const int area = overworld_screen_index;
    memset(sprite_where_in_overworld, 0, kHomes);
    if (dead) memcpy(overworld_sprite_was_loaded, dead, 0x200);
    else memset(overworld_sprite_was_loaded, 0, 0x200);
    Overworld_LoadSprites();
    g_num_left = g_left_there[area].count, memcpy(g_left, g_left_there[area].left, sizeof(g_left));
    const int sheet = SheetOf(area, g_zenv.ppu->cgram), first = s->num_parts;
    memcpy(there, g_ram, kRam);
    for (int n = 0; n < kHomes; n++) {
      if (!sprite_where_in_overworld[n] || sprite_where_in_overworld[n] >= 0xf4 || (overworld_sprite_was_loaded[n >> 3] & 0x80 >> (n & 7))) continue;
      if (Seamless_Away(area, n)) continue;
      const Left *l = FindLeft(n);
      int x = ((n & 0xf) << 4 | (n >> 8 & 3) << 8) + (sprcoll_x_base & 0xff00), y = ((n & 0xf0) | (n >> 10) << 8) + (sprcoll_y_base & 0xff00);
      if (l) x = l->vars[1] | l->vars[3] << 8, y = l->vars[0] | l->vars[2] << 8;
      if (!IsSeen(x, y)) continue;
      DrawWaiting(s, n);
      memcpy(g_ram, there, kRam);
    }
    for (int i = first; i < s->num_parts; i++) s->parts[i].sheet = sheet;
    memcpy(g_ram, ram, kRam), memcpy(g_owner, g_owner_copy, sizeof(g_owner));
  }
  if (any) g_num_left = num_left, memcpy(g_left, left, sizeof(left));
}

// The way through the mirror. The game exchanges its tiles, map and colours one after the other. Here the old world stays
// complete until the picture is all white, and the new one is complete when it shows up.
static struct {
  bool on, swapped;
  int start;                       // the step of the fading in which the new world was ready
  uint16 before[256], colours[256];  // the colours of the old world, and those to draw with
} g_warp;

// Returns whether the old world has to stay.
static bool FollowWarp(Hd2dScene *s) {
  const Ppu *ppu = g_zenv.ppu;
  const bool outside = main_module_index == 9 && (submodule_index == 35 || submodule_index == 34 || submodule_index == 44 || submodule_index == 43) && subsubmodule_index >= 1 && subsubmodule_index <= 3 && HDMAEN_copy;
  const bool on = outside || (main_module_index == 21 && submodule_index >= 1 && submodule_index <= 4);
  if (on && !g_warp.on) g_warp.swapped = !s->valid;
  if (!on) memcpy(g_warp.before, ppu->cgram, sizeof(g_warp.before));
  g_warp.on = s->warp = on;
  if (!on) { s->white = 0; return false; }
  const int step = palette_filter_countdown;
  if (!g_warp.swapped && overworld_map_state >= 14) g_warp.swapped = true, g_warp.start = step;
  if (!g_warp.swapped) s->white = IntMin(step, 24) / 24.0f;
  else s->white = IntMax(66 - step, 0) / (float)IntMax(66 - g_warp.start, 1);
  if (s->white > 1 || (g_warp.swapped && darkening_or_lightening_screen == 2)) s->white = 1;
  // The game bleaches the colours themselves. Link keeps his.
  memcpy(g_warp.colours, ppu->cgram, sizeof(g_warp.colours));
  for (int i = 0; i < 240; i++) g_warp.colours[i] = g_warp.swapped ? aux_palette_buffer[i ? i : 32] : g_warp.before[i];
  for (int i = 0; i < 30; i++) s->wave[i] = (int16)(hdma_table_dynamic[i * 8] - BG2HOFS_copy2);
  for (int i = 0; i < 30; i++) if (s->wave[i] > 64 || s->wave[i] < -64) s->wave[i] = 0;
  s->opens = g_warp.swapped;
  return !g_warp.swapped;
}

bool Hd2dScene_Available(void) {
  if (g_in_story) return true;
  if (Hd2dStage_Floors()) return false;
  const Ppu *ppu = g_zenv.ppu;
  int module = main_module_index;
  if (module == 14)
    module = saved_module_for_menu;
  // 15 and 16: the game closes or opens a circle around Link, 17: he falls through a hole into a cave
  // 18: he has died, 19 and 22: a boss is defeated, 21: Agahnim throws him into the other world, 23: the game is saved, 24: Ganon flees to the pyramid
  // 11 is for special areas, but it also fades the common one out before and in after them.
  const bool between = (module == 11 || (module >= 15 && module <= 24 && module != 20)) && (player_is_indoors || BYTE(overworld_screen_index) < 0x80 || SpecialArea());
  if (module == 25) return subsubmodule_index >= 5 && subsubmodule_index <= 14 && ppu->mode == 1 && !ppu->forcedBlank;  // the room of the Triforce
  const bool credits = (module == 26 && submodule_index < 32) ||  // the sixteen places it shows, and the rooms of the story before the title
                       (module == 20 && attract_sequence >= 2 && attract_sequence <= 4 && attract_state >= 4 && attract_state != 7 && attract_state != 9);
  return (module == 7 || (module == 9 && !player_is_indoors) || between || credits) &&
     ppu->mode == 1 && !ppu->forcedBlank && ((ppu->screenEnabled[0] & 2) || (main_module_index == 18 && submodule_index >= 3));
}

// The way into the next area. The game exchanges tiles, colours and map one after the other, around the woods in a black
// picture. Here the old area stays complete until the new one has been built, its neighbour can be seen beyond the border
// anyway. Then the new one is shown with its own tiles and colours, no matter how far the game has come with them.
static struct {
  enum { kNone, kOld, kBuilds, kNew } state;
  uint16 chars[1024 * 16], cgram[256];  // of the old area
  uint16 vram[0x8000], colours[256];    // to draw with
  uint16 next_vram[0x8000], next_colours[256];
  uint8 mood, screen, when;  // when: the step of the game it was taken in
  uint16 figures_of[0x1000];
  bool with_old;
  bool ready, rain, behind, on, half, dark, figures, hud;
  float sky_end;
  int x, y;
  uint16 fixed;
} g_cross;
static Hd2dScene g_next;

static bool Crossing(void) {
  return main_module_index == 9 && !player_is_indoors && overworld_screen_index < 0x80 && ((submodule_index >= 1 && submodule_index <= 8) || (submodule_index >= 13 && submodule_index <= 22));
}
bool Hd2d_NoFade(void) { return g_cross.state != kNone && Hd2d_IsOn(0) && Crossing(); }

// Link and all that is not of an area. The tiles kept for the ground reach over them, but they must stay as they are now,
// else he would be stuck in the step in which he left and change to another one when the new area takes over.
static void LiveFigures(uint16 *vram) { memcpy(vram + 0x4000, g_zenv.ppu->vram + 0x4000, 0x1000 * 2); }

static void OwnTiles(uint16 *vram, uint16 *colours) {  // of the new area
  const Ppu *ppu = g_zenv.ppu;
  const Hd2dLook *look = &g_looks[LookOf(overworld_screen_index, true) - 1];
  uint16 *to = vram + ppu->bgLayer[1].tileAdr;
  memcpy(vram, ppu->vram, 0x10000);
  memcpy(to, look->chars, sizeof(look->chars));
  LiveFigures(vram);
  if (OnMountain(g_cross.screen) == OnMountain(overworld_screen_index))  // the water goes on moving
    memcpy(to + kHd2dMovingTile * 16, ppu->vram + ppu->bgLayer[1].tileAdr + kHd2dMovingTile * 16, kHd2dMovingTiles * 32);
  memcpy(vram + 0x5000, &g_ram[0x10000], 0x2000);  // the new figures, the game needs 16 steps for them
  memcpy(colours, aux_palette_buffer, 512);
  memcpy(colours + 1, look->colours + 1, 31 * 2), memcpy(colours + 33, look->colours + 33, 95 * 2);
  colours[0] = colours[32] = OnMountain(overworld_screen_index) ? 0 : look->colours[0];
}

static void TakeNext(Hd2dScene *s, bool wait) {
  const Hd2dScene *n = &g_next;
  const int cells = n->w * n->h;
  s->w = n->w, s->h = n->h, s->x0 = n->x0, s->y0 = n->y0, s->looks = n->looks, s->blocks = n->blocks, s->dark_world = n->dark_world;
  s->turtle = n->turtle, s->gate_opens = n->gate_opens, s->grove = n->grove, s->falls = n->falls, s->camp = n->camp, s->indoors = n->indoors;
  memcpy(s->words, n->words, cells * 2), memcpy(s->attr, n->attr, cells), memcpy(s->from, n->from, cells * 4), memcpy(s->look, n->look, cells);
  s->map_version++;
  Hd2d_TakePrepared(s->map_version, wait);
}

static void FollowCrossing(Hd2dScene *s) {
  const bool on = Crossing(), there = (submodule_index >= 4 && submodule_index <= 8) || submodule_index >= 18;
  if (!on) {
    if (g_cross.state == kBuilds && main_module_index == 9 && submodule_index == 0 && !player_is_indoors) TakeNext(s, true);
    g_cross.state = kNone;
  } else if (g_cross.state == kNone) {
    if (g_cross.ready && Hd2d_IsOn(0) && (uint8)(frame_counter - g_cross.when) < 30) g_cross.state = kOld;
  } else if (g_cross.state == kOld && there) {
    CaptureMap(&g_next);
    OwnTiles(g_cross.next_vram, g_cross.next_colours);
    g_next.vram = g_cross.next_vram, g_next.cgram = g_next.full_colours = g_cross.next_colours, g_next.bg_tile_addr = g_zenv.ppu->bgLayer[1].tileAdr;
    Hd2d_Prepare(&g_next);
    g_cross.state = kBuilds;
  } else if (g_cross.state == kBuilds && Hd2d_Prepared()) {
    TakeNext(s, false);
    g_cross.state = kNew;
  }
  s->crossing = g_cross.state != kNone;
  if (s->crossing && !g_cross.with_old) {
    int live = 0;
    for (int k = 0; k < 16; k++) live |= (sprite_state[k] != 0) << k;
    NoteOld(live);
    memcpy(g_old.chars, g_cross.figures_of, sizeof(g_old.chars)), memcpy(g_old.cgram, g_cross.cgram, sizeof(g_old.cgram));
  } else if (g_old.mask) {
    int still = 0;
    for (int k = 0; k < 16; k++) still |= (IsOld(k) ? 1 : 0) << k;
    NoteOld(main_module_index == 9 && !player_is_indoors ? g_old.mask & still : 0);
  }
  g_cross.with_old = s->crossing;
  s->old_figures = g_old.chars, s->old_colours = g_old.cgram;
  if (s->crossing) {
    s->to_x0 = overworld_offset_base_x * 8 - kHd2dMargin * 8, s->to_y0 = overworld_offset_base_y - kHd2dMargin * 8;
    s->to_w = (overworld_area_is_big ? 128 : 64) + kHd2dMargin * 2;
  }
}

// What the picture is drawn with on the way.
static void CrossingLook(Hd2dScene *s) {
  const Ppu *ppu = g_zenv.ppu;
  s->cover_stays = g_cross.state == kOld || g_cross.state == kBuilds;
  if (!s->crossing) return;
  if (g_cross.state == kNew) OwnTiles(g_cross.vram, g_cross.colours);
  else {
    const int at = ppu->bgLayer[1].tileAdr;
    memcpy(g_cross.vram, ppu->vram, 0x10000);
    memcpy(g_cross.vram + at, g_cross.chars, sizeof(g_cross.chars));
    LiveFigures(g_cross.vram);
    if (OnMountain(g_cross.screen) == OnMountain(overworld_screen_index)) memcpy(g_cross.vram + at + kHd2dMovingTile * 16, ppu->vram + at + kHd2dMovingTile * 16, kHd2dMovingTiles * 32);
    memcpy(g_cross.colours, g_cross.cgram, sizeof(g_cross.colours));
    if (g_cross.state == kBuilds) memcpy(g_cross.vram + 0x5000, &g_ram[0x10000], 0x2000), memcpy(g_cross.colours + 128, aux_palette_buffer + 128, 256);
  }
  s->vram = g_cross.vram, s->cgram = s->full_colours = g_cross.colours;
}

static void KeepForCrossing(const Hd2dScene *s) {
  const Ppu *ppu = g_zenv.ppu;
  g_cross.ready = main_module_index == 9 && submodule_index == 0 && !player_is_indoors && !s->indoors && overworld_screen_index < 0x80 && s->w;
  if (!g_cross.ready) return;
  memcpy(g_cross.chars, ppu->vram + ppu->bgLayer[1].tileAdr, sizeof(g_cross.chars)), memcpy(g_cross.cgram, ppu->cgram, sizeof(g_cross.cgram));
  memcpy(g_cross.figures_of, ppu->vram + 0x5000, sizeof(g_cross.figures_of));
  g_cross.when = frame_counter, g_cross.screen = overworld_screen_index, g_cross.mood = s->mood, g_cross.rain = s->rain, g_cross.behind = s->cover_behind, g_cross.on = s->cover_on;
  g_cross.half = s->cover_half, g_cross.dark = s->cover_dark, g_cross.figures = s->cover_figures, g_cross.hud = s->hud_on;
  g_cross.sky_end = s->sky_end, g_cross.x = s->cover_x, g_cross.y = s->cover_y, g_cross.fixed = s->cover_fixed;
}

// Where the game darkens its colours one by one, lawn and neighbours would stay bright. Here all of the picture gets dark.
static float EvenFade(Hd2dScene *s) {
  static uint16 colours[256];
  const bool fades = !s->crossing && !s->warp && !player_is_indoors && ((main_module_index == 9 && (submodule_index == 23 || submodule_index == 28 || submodule_index == 36 || submodule_index == 41)) || main_module_index == 11);
  if (!fades) return 1;
  int now = 0, full = 0;
  for (int i = 32; i < 128; i++)
    for (int k = 0; k < 15; k += 5) now += s->cgram[i] >> k & 31, full += aux_palette_buffer[i] >> k & 31;
  if (!full || now * 50 >= full * 49) return 1;
  memcpy(colours, aux_palette_buffer, sizeof(colours));
  s->cgram = s->full_colours = colours;
  return (float)now / full;
}

unsigned char Hd2d_Frozen(unsigned char tile) {
  if (tile != 0x09 || !Hd2d_TreesBare() || (link_x_coord < 1024 && link_y_coord > 3072)) return tile;
  const char *kind = getenv("ICE");
  return kind ? (unsigned char)strtol(kind, NULL, 16) : 0x0f;
}

bool Hd2d_TreesBare(void) { return !player_is_indoors && Hd2d_IsOn(0) && Hd2d_Winter() > 0.5f; }

// Who leaves footprints: 0 nobody that flies, creeps, burrows, floats or never moves, 1 small feet, 2 like Link, 3 large ones.
static int WalksOnFeet(int type) {
  switch (type) {
  case 0x08: case 0x0a: case 0x0b: case 0x0e: case 0x13: case 0x58: case 0x5a: case 0x6d: case 0xc9: return 1;
  case 0x11: case 0x53: case 0xd0: return 3;
  case 0x0d: case 0x12: case 0x22: case 0x27: case 0x29: case 0x2a: case 0x2b: case 0x34: case 0x3c: case 0x3d: case 0x41: case 0x42: case 0x43: case 0x45:
  case 0x46: case 0x47: case 0x48: case 0x49: case 0x4a: case 0x4b: case 0x56: case 0x6a: case 0x6b: case 0x74: case 0x76: case 0xad: case 0xc4: return 2;
  }
  return 0;
}

// Whose breath shows in the cold: nobody made of stone or slime, but also people who only stand there.
static int Breathes(int type) {
  switch (type) {
  case 0x0d: case 0x0e: case 0x53: case 0x58: case 0x5a: case 0xc9: return 0;
  case 0x2c: case 0x39: case 0x73: case 0x75: case 0x76: return 2;
  }
  return WalksOnFeet(type);
}

static int LooksTo(int k) {
  const int type = sprite_type[k];
  if (type == 0x2c || type == 0x39 || type == 0x73 || type == 0x75) return 2;
  const bool soldier = (type >= 0x41 && type <= 0x4b && type != 0x44) || type == 0x6a || type == 0x6b;
  return (soldier ? sprite_head_dir[k] : sprite_D[k]) & 3;
}

static const Hd2dScene *Capture(void) {
  static Hd2dScene s;
  static bool was_warp;
  const Ppu *ppu = g_zenv.ppu;
  s.valid = Hd2dScene_Available();
  // While it loads a place the game shows nothing at all.
  s.black = ppu->forcedBlank || main_module_index == 6 || main_module_index == 8 || main_module_index == 10;
  FollowCrossing(&s);
  if (s.crossing) s.black = false, s.valid = true;
  if (s.black) s.valid = false;
  if (!s.valid) {
    s.lamp = false;
    return &s;
  }
  // On the way into another area the game names the new one three steps before it has
  // unpacked its map. Until then the old map stays.
  bool unpacking = main_module_index == 9 && submodule_index >= 1 && submodule_index <= 3;
  static struct { uint8 mood; bool rain, behind, on, half, dark, figures; float sky_end; int x, y; uint16 fixed; } kept;
  const bool stays = FollowWarp(&s) && s.w != 0;
  if (stays && !was_warp) kept.mood = s.mood, kept.rain = s.rain, kept.behind = s.cover_behind, kept.on = s.cover_on, kept.half = s.cover_half, kept.dark = s.cover_dark, kept.figures = s.cover_figures, kept.sky_end = s.sky_end, kept.x = s.cover_x, kept.y = s.cover_y, kept.fixed = s.cover_fixed;
  was_warp = stays;
  const bool flees = main_module_index == 24 && overworld_map_state >= 2 && overworld_map_state <= 4 && s.w != 0;  // the room fades out, the game is outside already
  if (stays || flees || (s.crossing && g_cross.state != kNew)) {}
  else if (player_is_indoors) CaptureRoom(&s), s.open_world = false;
  else if (!unpacking || s.w == 0) CaptureMap(&s);
  g_shown = &s;
  s.story_night = sram_progress_indicator < 2;
  s.staged = main_module_index == 20 || main_module_index == 25 || main_module_index == 26;
  s.num_parts = s.num_stones = s.num_lights = 0, s.crown.on = false;
  memset(&s.spell, 0, sizeof(s.spell)), memset(&s.weapons, 0, sizeof(s.weapons));
  FollowJump();
  s.jump = g_jump;
  const int done = CaptureFar(&s);
  CaptureNeighbours(&s);
  CaptureSprites(&s, -1, done);
  AddShades(&s);
  s.vram = ppu->vram;
  s.cgram = s.warp ? g_warp.colours : ppu->cgram, s.full_colours = s.warp ? g_warp.colours : aux_palette_buffer;
  CrossingLook(&s);
  const float even = EvenFade(&s);
  s.bg_tile_addr = ppu->bgLayer[1].tileAdr;
  s.hud_tile_addr = ppu->bgLayer[2].tileAdr;
  s.hud_map_addr = ppu->bgLayer[2].tilemapAdr;
  s.hud_wide = ppu->bgLayer[2].tilemapWider, s.hud_high = ppu->bgLayer[2].tilemapHigher;
  s.hud_x = ppu->bgLayer[2].hScroll, s.hud_y = ppu->bgLayer[2].vScroll;
  s.hud_on = ppu->screenEnabled[0] & 4;
  const BgLayer *cover = &ppu->bgLayer[0];
  s.cover_dark = player_is_indoors && ppu->subtractColor;
  s.cover_on = (ppu->screenEnabled[1] & 1) && !(ppu->screenEnabled[0] & 1) && (ppu->mathEnabled & 2) && ppu->addSubscreen && (s.cover_dark || !ppu->subtractColor);
  s.dark = s.cover_dark && (ppu->mathEnabled & 2) && dung_want_lights_out;
  // The game clears the room header before it stops drawing the old lantern mask.
  const bool changing_room = main_module_index == 7 && (submodule_index == 2 || submodule_index == 17 ||
                                                        submodule_index == 18 || submodule_index == 19);
  s.lamp = s.dark && s.cover_on && (hdr_dungeon_dark_with_lantern || (changing_room && s.lamp));
  if (s.dark) s.cover_on = false;
  // The shadow of the bridge is a flat picture over the camp. On its walls the hard edges of it look like steps.
  if (SpecialArea() == 3) s.cover_on = false;
  s.cover_behind = (ppu->screenEnabled[1] & 1) && !(ppu->screenEnabled[0] & 1) && (ppu->mathEnabled & 0x22) == 0x20 && ppu->addSubscreen && !ppu->subtractColor;
  s.sky_end = s.cover_behind && overworld_screen_index == 0x5b ? s.y0 + kHd2dMargin * 8 + 320 : 0;
  s.cover_fixed = ppu->fixedColorR | ppu->fixedColorG << 5 | ppu->fixedColorB << 10;
  s.cover_half = ppu->halfColor, s.cover_figures = ppu->mathEnabled & 0x10;
  s.cover_tile_addr = cover->tileAdr, s.cover_map_addr = cover->tilemapAdr;
  memset(s.cover_water, 0, sizeof(s.cover_water));
  if (player_is_indoors && s.cover_on && !s.cover_dark)
    for (int i = 0; i < 64 * 64; i++)
      if (dung_bg1_attr_table[i] == 8 && !IsBlank(dung_bg1[i])) s.cover_water[dung_bg1[i] & 0x3ff] = true;
  // Water that is let in: a window in the picture shows how far it has come.
  s.cover_cut = s.cover_on && player_is_indoors && main_module_index == 7 && (submodule_index == 12 || submodule_index == 13);
  for (int i = 0; i < 224 && s.cover_cut; i++) s.cover_from_x[i] = hdma_table_dynamic[i], s.cover_to_x[i] = hdma_table_dynamic[i] >> 8;
  const bool night = player_is_indoors && ppu->subtractColor && !s.cover_on && !s.dark && !dung_want_lights_out && (ppu->mathEnabled & 2) && !(ppu->screenEnabled[1] & 0x1f);
  s.night[0] = night ? ppu->fixedColorR / 31.0f : 0, s.night[1] = night ? ppu->fixedColorG / 31.0f : 0, s.night[2] = night ? ppu->fixedColorB / 31.0f : 0;
  s.cover_wide = cover->tilemapWider, s.cover_high = cover->tilemapHigher;
  s.bg1_x = cover->hScroll, s.bg1_y = cover->vScroll + 1;
  s.cover_x = (int16)(cover->hScroll - ppu->bgLayer[1].hScroll), s.cover_y = (int16)(cover->vScroll - ppu->bgLayer[1].vScroll);
  AddShell(&s);
  AddCrystal(&s);
  if (!s.warp) {
    const int before = s.num_lights;
    AddBombos(&s), AddSpellLights(&s);
    if (!Hd2d_Shows(kHd2dFx_Magic)) memset(&s.spell, 0, sizeof(s.spell)), s.num_lights = before;  // only the drawings of the game are left
    AddLights(&s);
  }
  s.floor_moves = player_is_indoors && dung_hdr_collision_2 == 2 && FindFloor(&s);
  s.floor_x = (int16)dung_floor_x_offs, s.floor_y = (int16)dung_floor_y_offs;
  s.rain = s.cover_on && !player_is_indoors && BYTE(overlay_index) == 0x9f;
  s.brightness = s.crossing ? 1 : ppu->brightness / 15.0f * even;
  s.mood = kHd2dMood_None;
  if (!s.indoors && s.grove) s.mood = save_ow_event_info[0x80] & 0x40 ? kHd2dMood_GroveClear : kHd2dMood_GroveFog;
  else if (!s.indoors && s.falls) s.mood = kHd2dMood_Falls;
  else if (!s.indoors && s.cover_on && BYTE(overworld_screen_index) == 0) s.mood = BYTE(overlay_index) == 0x9d ? kHd2dMood_WoodsFog : BYTE(overlay_index) == 0x9e ? kHd2dMood_WoodsClear : kHd2dMood_None;
  else if (!s.indoors && s.rain && BYTE(overworld_screen_index) == 0x70 && main_module_index != 10 && main_module_index != 11) s.mood = kHd2dMood_Mire;
  else if (!s.indoors && !s.rain && main_module_index != 10 && main_module_index != 11) {
    switch (BYTE(overworld_screen_index)) {
    case 0x13: s.mood = kHd2dMood_Chapel; break;
    case 0x14: s.mood = kHd2dMood_Graves; break;
    case 0x18: s.mood = kHd2dMood_Village; break;
    case 0x2a: s.mood = kHd2dMood_Flute; break;
    case 0x35: s.mood = kHd2dMood_Lake; break;
    case 0x03: case 0x05: case 0x07: s.mood = kHd2dMood_Peak; break;
    case 0x43: case 0x45: case 0x47: s.mood = kHd2dMood_DarkPeak; break;
    case 0x33: case 0x34: case 0x3b: case 0x3c: s.mood = kHd2dMood_Meadow; break;
    case 0x30: s.mood = kHd2dMood_Desert; break;
    case 0x40: s.mood = kHd2dMood_Skull; break;
    case 0x58: s.mood = kHd2dMood_Outcasts; break;
    case 0x5b: s.mood = kHd2dMood_Pyramid; break;
    case 0x70: s.mood = kHd2dMood_Mire; break;
    case 0x75: s.mood = kHd2dMood_Ice; break;
    default: if (BYTE(overworld_screen_index) > 0x40 && BYTE(overworld_screen_index) < 0x80) s.mood = kHd2dMood_Dark;
    }
  }
  if (s.warp) s.cover_x = stays ? kept.x : (int16)(BG1HOFS_copy2 - BG2HOFS_copy2), s.cover_y = stays ? kept.y : (int16)(BG1VOFS_copy2 - BG2VOFS_copy2);
  if (stays) s.mood = kept.mood, s.rain = kept.rain, s.cover_behind = kept.behind, s.cover_on = kept.on, s.cover_half = kept.half, s.cover_dark = kept.dark, s.cover_figures = kept.figures, s.sky_end = kept.sky_end, s.cover_fixed = kept.fixed;
  if (s.cover_stays) {
    s.mood = g_cross.mood, s.rain = g_cross.rain, s.cover_behind = g_cross.behind, s.cover_on = g_cross.on, s.cover_half = g_cross.half, s.cover_dark = g_cross.dark;
    s.cover_figures = g_cross.figures, s.sky_end = g_cross.sky_end, s.cover_fixed = g_cross.fixed, s.cover_x = g_cross.x, s.cover_y = g_cross.y;
  }
  if (s.crossing) s.hud_on = g_cross.hud;
  KeepForCrossing(&s);
  if (getenv("SPUR")) {  // for checks: how bright Link's own colours are and how many pieces he has
    int light = 0, pieces = 0;
    for (int i = 240; i < 256; i++) for (int k = 0; k < 15; k += 5) light += s.cgram[i] >> k & 31;
    for (int i = 0; i < s.num_parts; i++) pieces += s.parts[i].figure >= 0 && s.parts[i].figure / 32 % 8 == kHd2dOwner_Link;
    uint32 live = 0, used = 0;
    for (int i = 0; i < 0x200; i++) live = live * 31 + ppu->vram[0x4000 + i], used = used * 31 + s.vram[0x4000 + i];
    printf("bild anim %d dma %x %x tiles %08x %08x cam %d,%d\n", link_animation_steps, dma_source_addr_3, dma_source_addr_0, live, used, BG2HOFS_copy2, BG2VOFS_copy2);
    printf("spur sub %d step %d cross %d area %x light %d pieces %d at %d,%d bright %.2f\n", submodule_index, subsubmodule_index, g_cross.state, overworld_screen_index, light, pieces, link_x_coord, link_y_coord, s.brightness);
  }
  if (s.indoors && !s.warp && BYTE(cur_palace_index_x2) < 28) s.mood = kHd2dMood_Palace + (BYTE(cur_palace_index_x2) >> 1);
  s.nowhere = main_module_index == 18 && !(ppu->screenEnabled[0] & 2);
  if (s.nowhere) {
    const uint16 c = ppu->cgram[0];
    const int add = ppu->mathEnabled & 0x20 ? 1 : 0, fixed[3] = { ppu->fixedColorR, ppu->fixedColorG, ppu->fixedColorB };
    for (int k = 0; k < 3; k++) s.nowhere_colour[k] = IntMin((c >> k * 5 & 31) + add * fixed[k], 31) / 31.0f;
    s.mood = kHd2dMood_None, s.rain = s.cover_on = s.cover_behind = s.dark = false, s.sky_end = 0;
  }
  const bool opens = main_module_index == 16 || (main_module_index == 7 && submodule_index == 15);
  s.iris = main_module_index != 15 && !opens && !(main_module_index == 18 && submodule_index == 3) ? -1 : (opens && !(main_module_index == 16 ? submodule_index : subsubmodule_index)) ? 0 : IntMin(spotlight_var1, 126) / 126.0f;
  s.iris_px = main_module_index == 14 && submodule_index == 5 && subsubmodule_index >= 2 ? spotlight_var1 : 0;
  if (s.iris_px) s.iris = 0.3f;
  s.bump = 0, s.flame = false;
  for (int k = 0; k < 10; k++) if (ancilla_type[k] == 0x2f) s.flame = true, s.flame_x = (int16)Ancilla_GetX(k) + 8, s.flame_y = (int16)Ancilla_GetY(k) + 12;
  for (int k = 0; k < 10; k++) if (ancilla_type[k] == 0x1d && !player_is_indoors) s.bump = 1 + (link_direction_facing >> 1 & 3);
  s.shake_x = (int16)bg1_x_offset, s.shake_y = (int16)bg1_y_offset;
  s.view_x = (int16)BG2HOFS_copy2 + 128, s.view_y = (int16)BG2VOFS_copy2 + 112;
  s.in_pipe = s.indoors && link_visibility_status == 12 && s.rooms[0].num_mouths;
  s.room_scroll = s.indoors && main_module_index == 7 && (submodule_index == 1 || submodule_index == 2);
  s.in_mouth = s.deep_in = false, s.caped = g_cape_first >= 0 && link_cape_mode;
  for (int k = 0; k < 16; k++)
    s.walks[k] = sprite_state[k] == 9 && sprite_z[k] == 0 ? WalksOnFeet(sprite_type[k]) : 0, s.walks_x[k] = (sprite_x_lo[k] | sprite_x_hi[k] << 8) + 8;
  for (int k = 0; k < 16; k++) s.breathes[k] = sprite_state[k] == 9 && sprite_z[k] == 0 ? Breathes(sprite_type[k]) : 0, s.heading[k] = LooksTo(k);
  s.heading[16] = link_direction_facing == 0 ? 3 : link_direction_facing == 2 ? 2 : link_direction_facing == 4 ? 1 : 0;
  for (int m = 0; s.indoors && m < s.rooms[0].num_mouths; m++) {
    const Hd2dRoom *r = &s.rooms[0];
    const int at = r->mouths[m], way = at >> 12, w = way < 2 ? 32 : 48, h = way < 2 ? 48 : 32;
    const int x = link_x_coord + 8 - s.x0 - (r->x + (at & 63)) * 8, y = link_y_coord + 20 - s.y0 - (r->y + (at >> 6 & 63)) * 8;
    if (x < 0 || y < (way == 0 ? -16 : 0) || x >= w || y >= h) continue;
    s.in_mouth = true;
    s.deep_in = way == 0 ? y > 12 : way == 2 ? x > 14 : way == 3 ? x < w - 14 : false;  // into one that opens to the south one can look
  }
  s.focus_x = link_x_coord + 8, s.focus_y = link_y_coord + 24 - g_jump_lift;
  s.below = PartBelow(kHd2dOwner_Link, 0);
  if (getenv("NOHUD")) s.hud_on = false;  // for pictures
  if (g_hd2d_dev_zoom > 1 && s.indoors) s.view_x = s.focus_x = s.x0 + s.rooms[0].x * 8 + 256, s.view_y = s.focus_y = s.y0 + s.rooms[0].y * 8 + 242, s.hud_on = s.cover_on = s.cover_behind = s.dark = false;
  return &s;
}

const Hd2dScene *Hd2dScene_CaptureArea(int screen, bool big) {
  static Hd2dScene s;
  overworld_screen_index = screen;
  overworld_area_is_big = big ? 0x20 : 0;
  overworld_offset_base_x = (screen & 7) * 64, overworld_offset_base_y = (screen >> 3 & 7) * 512;
  for (int k = 0; k < (big ? 4 : 1); k++)
    Overworld_DecompressAndDrawOneQuadrant(dung_bg2 + (k >> 1) * 32 * 64 + (k & 1) * 32, screen + (k >> 1) * 8 + (k & 1));
  CaptureMap(&s);
  s.vram = g_zenv.ppu->vram, s.cgram = g_zenv.ppu->cgram, s.full_colours = g_zenv.ppu->cgram, s.bg_tile_addr = g_zenv.ppu->bgLayer[1].tileAdr;
  return &s;
}

// Where Link may go next: the areas around him, the closest one first. Returns how many there are.
int Hd2dScene_Ahead(int areas[4]) {
  int count = 0;
  if (!Seamless_On() || main_module_index != 9) return 0;
  const int x = link_x_coord + 8, y = link_y_coord + 16, here = overworld_screen_index & 63;
  for (int far = 16; far <= 240; far += 16)
    for (int k = 0; k < 4; k++) {
      const int a = Seamless_AreaAt(x + far * ((k == 0) - (k == 1)), y + far * ((k == 2) - (k == 3)));
      bool known = a < 0 || a == here;
      for (int i = 0; i < count; i++) known |= areas[i] == a;
      if (!known && count < 4) areas[count++] = a;
    }
  return count;
}

// The map as it will be when he is there. Holds all that Terrain needs, so another thread may work with it.
void Hd2dScene_CaptureAhead(Hd2dScene *s, int area) {
  static uint8 ram[kRam];
  static uint16 vram[0x8000];
  const uint32_t version = s->map_version;
  bool moves[kHd2dMaxLooks];
  for (int i = 0; i < kHd2dMaxLooks; i++) moves[i] = g_looks[i].moves;
  memcpy(ram, g_ram, kRam), memcpy(vram, g_zenv.vram, sizeof(vram));
  Seamless_ShowLoaded(true);
  const int old = overworld_screen_index;
  Seamless_Pretend(area);
  Seamless_LoadDrawings(old);
  CaptureMap(s);
  memcpy(s->own_vram, g_zenv.vram, sizeof(s->own_vram));
  memcpy(s->own_colours, aux_palette_buffer, sizeof(s->own_colours));
  s->vram = s->own_vram, s->bg_tile_addr = 0x2000, s->cgram = s->full_colours = s->own_colours;
  s->map_version = version + 1;
  for (int i = 0; i < kHd2dMaxLooks; i++) g_looks[i].moves = moves[i];
  Seamless_ShowLoaded(false);
  memcpy(g_ram, ram, kRam), memcpy(g_zenv.vram, vram, sizeof(vram));
}

// The credits and the story before the title show places without Link. For the capture he stands in the middle of the picture.
const Hd2dScene *Hd2dScene_Capture(void) {
  const bool story = main_module_index == 20;
  if ((!story && main_module_index != 26) || !Hd2dScene_Available()) return Capture();
  const uint16 x = link_x_coord, y = link_y_coord, h = BG2HOFS_copy2, v = BG2VOFS_copy2;
  const uint8 inside = player_is_indoors;
  attract_sequence_kept = story ? attract_sequence : 0, attract_state_kept = story ? attract_state : 0;
  if (story) {  // the picture is given within the room
    player_is_indoors = 1;
    BG2HOFS_copy2 = (dungeon_room_index & 15) * 512 + (BG2HOFS_copy & 511), BG2VOFS_copy2 = (dungeon_room_index >> 4) * 512 + (BG2VOFS_copy & 511);
  }
  link_x_coord = BG2HOFS_copy2 + 120, link_y_coord = BG2VOFS_copy2 + 100;
  g_in_story = true;  // the story counts its scenes where the game keeps Link's place
  const Hd2dScene *s = Capture();
  g_in_story = false;
  link_x_coord = x, link_y_coord = y, BG2HOFS_copy2 = h, BG2VOFS_copy2 = v, player_is_indoors = inside;
  return s;
}

// The land behind the title: the game loads it in the way it does for the credits, and gets all of its memory back.
Hd2dScene *Hd2dScene_Land(float time) {
  static Hd2dScene land;
  static uint16_t vram[0x8000], colours[256];
  if (!land.w) {
    uint8 *ram = malloc(0x20000);
    Ppu *ppu = malloc(sizeof(Ppu));
    Dma *dma = malloc(sizeof(Dma));
    memcpy(ram, g_ram, 0x20000), memcpy(ppu, g_zenv.ppu, sizeof(Ppu)), memcpy(dma, g_zenv.dma, sizeof(Dma));
    main_module_index = 26, submodule_index = subsubmodule_index = 0, is_in_dark_world = savegame_is_darkworld = 0;
    sram_progress_indicator = 3, sram_progress_flags = 0xff;
    memset(save_ow_event_info, 0, 128);
    Credits_LoadScene_Overworld_PrepGFX();
    Credits_LoadScene_Overworld_Overlay();
    Credits_LoadScene_Overworld_LoadMap();
    memset(sprite_state, 0, 16), memset(oam_buf, 0xf0, sizeof(OamEnt) * 128);
    submodule_index = 1;
    const uint16 x = link_x_coord, y = link_y_coord;
    link_x_coord = BG2HOFS_copy2 + 120, link_y_coord = BG2VOFS_copy2 + 100;
    g_in_story = true;
    g_zenv.ppu->forcedBlank = false;
    g_zenv.ppu->bgLayer[1].tileAdr = 0x2000;
    Capture();
    memcpy(&land, g_shown, sizeof(land));
    g_in_story = false;
    link_x_coord = x, link_y_coord = y;
    memcpy(vram, g_zenv.ppu->vram, sizeof(vram));
    memcpy(colours, main_palette_buffer, sizeof(colours));
    memcpy(g_ram, ram, 0x20000), memcpy(g_zenv.ppu, ppu, sizeof(Ppu)), memcpy(g_zenv.dma, dma, sizeof(Dma));
    free(ram), free(ppu), free(dma);
    Hd2dFar_Forget();
    land.map_version |= 1u << 30;
    land.vram = vram, land.cgram = land.full_colours = colours;
    land.num_parts = land.num_stones = land.num_lights = 0, land.crown.on = false;
    memset(&land.spell, 0, sizeof(land.spell)), memset(&land.weapons, 0, sizeof(land.weapons));
    land.valid = true, land.black = land.hud_on = land.cover_on = land.cover_behind = land.dark = false, land.story_night = false;
    land.iris = -1, land.brightness = 1, land.jump.on = false;
  }
  if (main_module_index == 26) time *= 1.8f;
  land.view_x = land.focus_x = 2040 + 150 * sinf(time * 0.045f), land.view_y = land.focus_y = 1740 + (main_module_index == 26 ? 200 : 60) * sinf(time * 0.031f + 0.6f);
  return &land;
}
