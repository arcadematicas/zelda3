// Headless development tool for the HD-2D renderer. Only runs with
//   ./zelda3 --hd2d-dev <mode> ...
//
//   scan <ref 0-12> <frames> <every> <outdir>   replay a reference save, log areas and write 2D frames
//   save <ref 0-12> <frame> <slot> [gloves]     replay up to <frame>, then store saves/save<slot>.sav
//        gloves: 1 power glove, 2 titan's mitt, to try lifting stones
//   reveal <slot> <slot>                        open the entrances hidden under big stones, store the result
//   fly  <ref 0-12> <frame> <place 0-7, -1: stay> <slot>   travel with the bird, store the result
//   map  <slot> <out.ppm> <attr.ppm>            draw the loaded overworld area and its tile attributes
//   shot <slot> <frames> <buttons> <w> <h> <out.ppm>
//   place <slot> <x> <y> <new slot>           put Link somewhere else in the area and save that
//   look <slot> <x> <y> <w> <h> <out.ppm>       put Link somewhere else in the area and take a picture
//   toggle <slot>        check the H key: 3D on, off, on
//   tour <ref 0-12> <first> <frames> <every> <outdir>   replay a reference save in HD-2D
//        load a state, run it while holding <buttons> (hex), write the HD-2D picture
#include <math.h>
#include <stdio.h>
#include <SDL.h>
#include "third_party/gl_core/gl_core_3_1.h"
#include "hd2d/settings.h"
#include "hd2d/language.h"
#include "hd2d/sound.h"
#include "src/sprite_main.h"
#include "src/audio.h"
extern int16 g_dsp_effects[534 * 2];
#include "src/config.h"
#include "src/variables.h"
#include "src/hd_cheats.h"
#include "src/hd_rewind.h"
#include "src/util.h"
#include "hd2d/hd2d.h"
#include "hd2d/scene.h"
#include "hd2d/seamless.h"
#include "hd2d/teleport.h"
#include "hd2d/stage.h"
#include "src/config.h"
#include <stdlib.h>
#include <string.h>
#include "src/types.h"
#include "src/variables.h"
#include "src/zelda_rtl.h"
#include "src/dungeon.h"
#include "src/overworld.h"
#include "src/tile_detect.h"
#include "src/load_gfx.h"
#include "src/misc.h"
#include "src/sprite.h"
#include "src/ancilla.h"
#include "src/player.h"
#include "src/assets.h"
#include "snes/ppu.h"
#include "hd2d/dev.h"
#include "hd2d/drama.h"
#include "hd2d/figures.h"
int Sprite_SpawnFireball(int k);

static uint32 g_pix[256 * 240];

void Hd2dDev_WritePpm(const char *name, const uint32 *px, int w, int h) {
  FILE *f = fopen(name, "wb");
  if (!f) { perror(name); exit(1); }
  fprintf(f, "P6\n%d %d\n255\n", w, h);
  for (int i = 0; i < w * h; i++) {
    uint8 c[3] = { px[i] >> 16, px[i] >> 8, px[i] };
    fwrite(c, 1, 3, f);
  }
  fclose(f);
}

static void Shot(const char *name) {
  ZeldaDrawPpuFrame((uint8 *)g_pix, 256 * 4, kPpuRenderFlags_NewRenderer | kPpuRenderFlags_NoSpriteLimits);
  Hd2dDev_WritePpm(name, g_pix, 256, 224);
}

static uint32 Color(uint16 c) {
  int r = c & 31, g = c >> 5 & 31, b = c >> 10 & 31;
  return (r << 3 | r >> 2) << 16 | (g << 3 | g >> 2) << 8 | (b << 3 | b >> 2);
}

static void DumpMap(const char *out, const char *attr_out) {
  int n = overworld_area_is_big ? 64 : 32, w = n * 16;
  uint32 *px = calloc(w * w, 4), *at = calloc(w * w, 4);
  const Ppu *ppu = g_zenv.ppu;
  for (int ty = 0; ty < n * 2; ty++) {
    for (int tx = 0; tx < n * 2; tx++) {
      uint16 m16 = dung_bg2[(ty >> 1) * 64 + (tx >> 1)];
      uint16 t = GetMap16toMap8Table()[m16 * 4 + (ty & 1) * 2 + (tx & 1)];
      uint8 attr = GetMap8toTileAttr()[t & 0x1ff];
      const uint16 *src = &ppu->vram[(ppu->bgLayer[1].tileAdr + (t & 0x3ff) * 16) & 0x7fff];
      for (int y = 0; y < 8; y++) {
        int row = t & 0x8000 ? 7 - y : y;
        for (int x = 0; x < 8; x++) {
          int s = t & 0x4000 ? x : 7 - x;
          int p = (src[row] >> s & 1) | (src[row] >> (s + 8) & 1) << 1 | (src[row + 8] >> s & 1) << 2 | (src[row + 8] >> (s + 8) & 1) << 3;
          uint32 c = Color(ppu->cgram[p ? (t >> 10 & 7) * 16 + p : 0]);
          int i = (ty * 8 + y) * w + tx * 8 + x;
          px[i] = c;
          // red: attribute, green: priority bit, blue: palette index is transparent
          at[i] = attr << 16 | (t & 0x2000 ? 255 : 0) << 8 | (p ? 0 : 255);
        }
      }
    }
  }
  Hd2dDev_WritePpm(out, px, w, w);
  char name[1024];
  snprintf(name, sizeof(name), "%s.blocks", out);
  FILE *f = fopen(name, "w");
  for (int y = 0; y < n; y++)
    for (int x = 0; x < n; x++) fprintf(f, "%x%c", dung_bg2[y * 64 + x], x == n - 1 ? '\n' : ' ');
  fclose(f);
  Hd2dDev_WritePpm(attr_out, at, w, w);
  printf("map area=%02x big=%d link=%d,%d base=%d,%d bg2ofs=%d,%d mode=%d TM=%02x TS=%02x tiles=%x,%x\n", overworld_screen_index, overworld_area_is_big,
    link_x_coord, link_y_coord, overworld_offset_base_x * 8, overworld_offset_base_y, BG2HOFS_copy2, BG2VOFS_copy2, ppu->mode,
    ppu->screenEnabled[0], ppu->screenEnabled[1], ppu->bgLayer[0].tileAdr, ppu->bgLayer[1].tileAdr);
}

static bool g_toggle_test;

static void SavePicture(const char *out, GLuint fbo, int w, int h) {
  uint32 *px = malloc(w * h * 4), *flip = malloc(w * h * 4);
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glReadPixels(0, 0, w, h, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, px);
  for (int y = 0; y < h; y++) memcpy(flip + y * w, px + (h - 1 - y) * w, w * 4);
  Hd2dDev_WritePpm(out, flip, w, h);
  free(px), free(flip);
}

// slot >= 256: replay that reference save and write a picture every `every` frames into directory `out`
static int g_look_x, g_look_y;  // where to put Link, for a look at another place of the area
static int g_look_area = -1;    // and in which area, -1 for the one of the saved state

// Loads another area the way the bird does, without the flight.
static void GoToArea(int area) {
  if (getenv("NOSWORD")) save_ow_event_info[0x80] &= ~0x40;  // the fog still lies over the forest
  overworld_area_index = overworld_screen_index = area;
  savegame_is_darkworld = area & 0x40;
  link_x_coord = (area & 7) * 512 + 256, link_y_coord = (area >> 3 & 7) * 512 + 256;
  if (g_look_x) link_x_coord = g_look_x, link_y_coord = g_look_y;
  ow_entrance_value = 0, big_rock_starting_address = 0;
  Overworld_LoadNewScreenProperties();
  FluteMenu_LoadSelectedScreenPalettes();
  uint8 t = area & 0xbf;
  DecompressAnimatedOverworldTiles((t == 3 || t == 5 || t == 7) ? 0x58 : 0x5a);
  InitializeTilesets();
  overworld_offset_base_x = (area & 7) * 64, overworld_offset_base_y = (area >> 3 & 7) * 512;
  bool big = !kOverworldMapIsSmall[area & 63];
  overworld_area_is_big = big ? 0x20 : 0;
  sprcoll_x_base = (area & 7) * 512, sprcoll_y_base = (area >> 3 & 7) * 512, sprcoll_x_size = sprcoll_y_size = big ? 1024 : 512;  // else thrown things break at once
  for (int k = 0; k < (big ? 4 : 1); k++)
    Overworld_DecompressAndDrawOneQuadrant(dung_bg2 + (k >> 1) * 32 * 64 + (k & 1) * 32, area + (k >> 1) * 8 + (k & 1));
  BG2HOFS_copy2 = link_x_coord - 120, BG2VOFS_copy2 = link_y_coord - 100;
  BG1HOFS_copy2 = BG2HOFS_copy2, BG1VOFS_copy2 = BG2VOFS_copy2;
  Overworld_LoadOverlays2();
  for (int k = 0; k < 16; k++) sprite_state[k] = 0;
  void Sprite_ReloadAll_Overworld(void);  // who lives here, not in the area of the saved state
  Sprite_ReloadAll_Overworld();
  main_module_index = 9, submodule_index = 0, subsubmodule_index = 0, INIDISP_copy = 15;
}

static bool g_pairs;  // the 2D picture next to every 3D one
static int g_then = -1, g_item;  // buttons from the 9th frame on, and the item for Y
static int g_enter = -1, g_warp = -1;

static void GoInside(int entrance) {
  if (getenv("FLOOD")) for (int k = 0; k < 0x128; k++) save_dung_info[k] |= 0x180;
  if (getenv("ROOM")) kEntranceData_rooms[entrance] = strtol(getenv("ROOM"), NULL, 16);  // it leads to this room
  which_entrance = entrance;
  main_module_index = 6, submodule_index = subsubmodule_index = 0;
  for (int i = 0; i < 400 && (i < 10 || main_module_index != 7 || submodule_index != 0); i++) ZeldaRunFrame(0);
  countdown_for_blink = 0, link_cape_mode = 0;
  for (int k = 0; k < 30; k++) ZeldaRunFrame(0);
  if (g_warp >= 0) {  // like a warp tile
    if (getenv("ITEM")) save_dung_info[g_warp] = 0;  // its chests are closed again
    submodule_index = 21, subsubmodule_index = 0;
    BYTE(dungeon_room_index_prev) = dungeon_room_index, BYTE(dungeon_room_index) = g_warp;
    for (int i = 0; i < 400 && (i < 10 || submodule_index != 0); i++) ZeldaRunFrame(0);
    InitializeTilesets();  // a warp tile only leads to rooms with the same drawings
    if (!g_look_x) g_look_x = (g_warp & 15) * 512 + 248, g_look_y = (g_warp >> 4) * 512 + 290;
  }
}

// Tells the game in which quarter of the room Link is now and how far its own picture may move there.
static void SettleInRoom(void) {
  const int left = link_x_coord & ~511, top = link_y_coord & ~511, qx = link_x_coord & 256, qy = link_y_coord & 256;
  link_quadrant_x = qx ? 1 : 0, link_quadrant_y = qy ? 2 : 0;
  Dungeon_AdjustForRoomLayout();
  room_bounds_x.a0 = room_bounds_x.a1 = left + qx, room_bounds_x.b0 = left, room_bounds_x.b1 = left + 256;
  room_bounds_y.a0 = top + qy, room_bounds_y.a1 = top + qy + 16, room_bounds_y.b0 = top, room_bounds_y.b1 = top + 272;
  const int kx = quadrant_fullsize_x >> 1, ky = quadrant_fullsize_y >> 1;
  BG2HOFS_copy2 = IntMin(IntMax(link_x_coord - 120, room_bounds_x.v[kx]), room_bounds_x.v[kx + 2]);
  BG2VOFS_copy2 = IntMin(IntMax(link_y_coord - 108, room_bounds_y.v[ky]), room_bounds_y.v[ky + 2]);
  BG1HOFS_copy2 = BG2HOFS_copy2, BG1VOFS_copy2 = BG2VOFS_copy2;
  camera_x_coord_scroll_low = 127 + BG2HOFS_copy2 - left, camera_x_coord_scroll_hi = camera_x_coord_scroll_low + 2;
  camera_y_coord_scroll_low = 120 + BG2VOFS_copy2 - top, camera_y_coord_scroll_hi = camera_y_coord_scroll_low + 2;
}

void Link_ReceiveItem(uint8 item, int chest_position);

// FILM=<file.mp4>: the pictures as a film, with the effects and the sounds of the place beside it (<file>.raw), without the music.
static FILE *g_film, *g_film_sound;

static void FilmBegin(const char *name, int w, int h) {
  char text[2048];
  snprintf(text, sizeof(text), "ffmpeg -loglevel error -y -f rawvideo -pix_fmt bgra -s %dx%d -r 60 -i - -vf vflip -c:v libx264 -preset veryfast -crf 12 -pix_fmt yuv420p '%s'", w, h, name);
  g_film = popen(text, "w");
  snprintf(text, sizeof(text), "%s.raw", name);
  g_film_sound = fopen(text, "wb");
}

static void FilmPicture(GLuint fbo, int w, int h, bool write) {
  int16 waste[735 * 2], sound[735 * 2];
  ZeldaRenderAudio(waste, 735, 1), ZeldaDiscardUnusedAudioFrames();
  for (int i = 0; i < 735; i++) {
    const float at = i * 533.0f / 735;
    const int k = (int)at;
    for (int c = 0; c < 2; c++) sound[i * 2 + c] = (int16)(g_dsp_effects[k * 2 + c] + (g_dsp_effects[k * 2 + 2 + c] - g_dsp_effects[k * 2 + c]) * (at - k));
  }
  Hd2dSound_Mix(sound, 735, 44100, g_dsp_effects);
  if (!write) return;
  uint8 *px = malloc(w * h * 4);
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glReadPixels(0, 0, w, h, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, px);
  fwrite(px, 4, w * h, g_film), fwrite(sound, 1, sizeof(sound), g_film_sound);
  free(px);
}

// Puts Link on every step of all ladders and stairs, one after the other, and notes how much of him is hidden.
static bool g_spots;
static int g_spot_place, g_spot_last, g_num_spots = -1, g_spot, g_spot_slot;
static bool g_spot_inside;
static struct { int x, y; } g_spot_at[8192];
bool Hd2dDev_Rung(float x, float y);

static bool SpotBefore(void) {
  if (g_num_spots >= 0 && g_spot < g_num_spots) {
    link_x_coord = g_spot_at[g_spot].x, link_y_coord = g_spot_at[g_spot].y;
    link_direction_facing = 0, link_health_current = 160, link_auxiliary_state = 0, link_player_handler_state = 0, submodule_index = 0;
    if (g_spot_inside) link_is_on_lower_level = link_is_on_lower_level_mirror = dung_bg2_attr_table[((link_y_coord + 22) >> 3 & 63) * 64 + ((link_x_coord + 8) >> 3 & 63)] == 0x1c;
    for (int k = 0; k < 16; k++) sprite_state[k] = 0;
    BG2HOFS_copy2 = IntMax(link_x_coord - 120, 0), BG2VOFS_copy2 = IntMax(link_y_coord - 100, 0);
    return true;
  }
  for (g_spot = 0; g_spot_place <= g_spot_last; g_spot_place++) {
    SaveLoadSlot(kSaveLoad_Load, g_spot_slot);
    ZeldaRunFrame(0);
    if (g_spot_inside) {
      kEntranceData_rooms[4] = g_spot_place;
      GoInside(4);
      if (dungeon_room_index != g_spot_place || main_module_index != 7) continue;
    } else {
      static bool done[128];
      if (done[g_spot_place]) continue;
      if (!kOverworldMapIsSmall[g_spot_place & 63]) for (int k = 0; k < 4; k++) done[(g_spot_place + (k >> 1) * 8 + (k & 1)) & 127] = true;
      GoToArea(g_spot_place);
    }
    g_num_spots = -1;
    return true;
  }
  return false;
}

static void SpotAfter(void) {
  if (g_num_spots >= 0) {
    if (link_x_coord == g_spot_at[g_spot].x && abs(link_y_coord - g_spot_at[g_spot].y) < 4)
      printf("spot %x %d %d %.3f\n", g_spot_place, link_x_coord, link_y_coord, g_hd2d_dev_hidden);
    g_spot++;
    if (g_spot == g_num_spots) g_spot_place++;
    return;
  }
  g_num_spots = 0;
  const int size = g_spot_inside || kOverworldMapIsSmall[g_spot_place & 63] ? 512 : 1024;
  const int px = g_spot_inside ? (g_spot_place & 15) * 512 : (g_spot_place & 7) * 512, py = g_spot_inside ? (g_spot_place >> 4) * 512 : (g_spot_place >> 3 & 7) * 512;
  for (int x = 8; x < size - 8; x += 8)
    for (int y = 28; y < size && g_num_spots < 8192; y += 4) {  // his feet
#define STEP(x, y) (g_spot_inside ? ({ const int c = ((y) >> 3) * 64 + ((x) >> 3), a = dung_bg2_attr_table[c] == 0x1c ? dung_bg1_attr_table[c] : dung_bg2_attr_table[c]; (a >= 0x1d && a <= 0x1f) || a == 0x22 || (a >= 0x3d && a <= 0x3f); }) : Hd2dDev_Rung(px + (x), py + (y)))
      if (STEP(x - 7, y - 2) && STEP(x + 6, y - 2)) g_spot_at[g_num_spots].x = px + x - 8, g_spot_at[g_num_spots++].y = py + y - 24;
    }
  if (!g_num_spots) g_spot_place++;
}

static int Render(int slot, int first, int frames, int every, int buttons, int w, int h, const char *out) {
  SDL_Init(SDL_INIT_VIDEO);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
  SDL_Window *win = SDL_CreateWindow("hd2d-dev", 0, 0, 64, 64, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
  if (!win || !SDL_GL_CreateContext(win)) { fprintf(stderr, "GL: %s\n", SDL_GetError()); return 1; }
  ogl_LoadFunctions();
  GLuint tex[2], fbo;
  glGenTextures(2, tex);
  glBindTexture(GL_TEXTURE_2D, tex[0]);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  glBindTexture(GL_TEXTURE_2D, tex[1]);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
  glGenFramebuffers(1, &fbo);
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex[1], 0);
  Hd2d_SetEnabled(!getenv("FLAT"), true);
  if (!getenv("BOOT")) SaveLoadSlot(slot >= 256 ? kSaveLoad_Replay : kSaveLoad_Load, slot);
  for (int i = 0; i < first; i++) ZeldaRunFrame(0);
  int drawn = 0;
  if (g_enter >= 0) ZeldaRunFrame(0), GoInside(g_enter);
  if (getenv("RAIN")) save_ow_event_info[0x70] &= ~0x20, sram_progress_indicator = 1;
  if (g_look_area >= 0) GoToArea(g_look_area);
  if (g_look_x) link_x_coord = g_look_x, link_y_coord = g_look_y, BG2HOFS_copy2 = g_look_x > 120 ? g_look_x - 120 : 0, BG2VOFS_copy2 = g_look_y > 100 ? g_look_y - 100 : 0;
  if (g_look_area >= 0 && g_look_x && getenv("EDGE")) {  // the camera stops at the edges of the area, as in the game
    const int x0 = (g_look_area & 7) * 512, y0 = (g_look_area >> 3 & 7) * 512, size = overworld_area_is_big ? 1024 : 512;
    BG2HOFS_copy2 = IntMin(IntMax(link_x_coord - 120, x0), x0 + size - 256), BG2VOFS_copy2 = IntMin(IntMax(link_y_coord - 100, y0), y0 + size - 224);
    BG1HOFS_copy2 = BG2HOFS_copy2, BG1VOFS_copy2 = BG2VOFS_copy2;
  }
  if (g_look_area >= 0) {  // between these the camera stands still
    camera_x_coord_scroll_low = link_x_coord + 9, camera_x_coord_scroll_hi = camera_x_coord_scroll_low - 2;
    camera_y_coord_scroll_low = link_y_coord + 13, camera_y_coord_scroll_hi = camera_y_coord_scroll_low - 2;
  }
  if (g_enter >= 0 && g_look_x) BG2HOFS_copy2 = g_look_x & ~255, BG2VOFS_copy2 = (g_look_y & ~255) + 16;  // the game begins to walk into the next room at the edge of the picture
  if (g_enter >= 0 && g_look_x && (getenv("KEEP") || getenv("SETTLE"))) SettleInRoom();
  if (getenv("LOW")) link_is_on_lower_level = link_is_on_lower_level_mirror = atoi(getenv("LOW"));  // 1: he walks on the lower floor, below the bridges
  if (getenv("CAMY")) BG2VOFS_copy2 = atoi(getenv("CAMY"));
  double worst = 0, total = 0;
  bool ok = false;
  if (getenv("FILM")) FilmBegin(getenv("FILM"), w, h);
  for (int i = 0; i < frames; i++) {
    if (g_film || getenv("TICK")) g_hd2d_dev_tick = i;
    if (g_spots && !SpotBefore()) break;
    if (getenv("ZOOM")) {  // <from>,<to>: the camera comes closer or goes away
      float a = 1, b = 1;
      sscanf(getenv("ZOOM"), "%f,%f", &a, &b);
      float t = (float)i / frames;
      t = t * t * (3 - 2 * t), g_hd2d_dev_zoom = a + (b - a) * t;
    }
    if (getenv("TOGGLE") && i == atoi(getenv("TOGGLE"))) Hd2d_SetEnabled(true, false);
    if (getenv("SCRIPT")) {  // <frame>:<buttons hex>,...
      for (const char *c = getenv("SCRIPT"); c; c = strchr(c, ',') ? strchr(c, ',') + 1 : NULL) {
        int from = 0, what = 0;
        if (sscanf(c, "%d:%x", &from, &what) == 2 && i >= from) buttons = what;
      }
    }
    if (g_toggle_test && (i == 60 || i == 120)) {
      if (FindCmdForSdlKey(SDLK_h, 0) != kKeys_ToggleHd2d) { printf("H is not mapped\n"); return 1; }
      Hd2d_Toggle();
    }
    if (g_toggle_test && i % 60 == 59) printf("frame %d: 3D %s\n", i, ok ? "on" : "off");
    if (g_item) current_item_y = g_item, link_item_bow = 2, link_item_hammer = link_item_bug_net = link_item_hookshot = link_item_fire_rod = link_item_cane_somaria = 1;
    if (getenv("HOLD") && i % 3 == 0) link_x_coord = g_look_x, link_y_coord = g_look_y;
    if (getenv("BTN2")) buttons = strtol(getenv(i < 60 ? "BTN1" : "BTN2"), NULL, 0);  // first these buttons, then those
    if (getenv("JUMP") && i && i % 40 == 0 && i / 40 <= atoi(getenv("JUMP"))) { char said[96]; Hd2dRooms_Step(1, said, sizeof(said)); puts(said); }
    if (getenv("WHAT")) for (int k = 0; k < 16; k++) if (sprite_type[k] == 0xec) sprite_C[k] = atoi(getenv("WHAT"));
    if (getenv("TORCH") && dung_want_lights_out)  // so many torches burn in a dark room
      dung_num_lit_torches = atoi(getenv("TORCH")), TS_copy = 0, overworld_fixed_color_plusminus = kLitTorchesColorPlus[dung_num_lit_torches & 3], COLDATA_copy0 = 0x20 | overworld_fixed_color_plusminus, COLDATA_copy1 = 0x40 | overworld_fixed_color_plusminus, COLDATA_copy2 = 0x80 | overworld_fixed_color_plusminus;
    if (getenv("CHEST") && i == 6) {  // opens the chest of a shop in front of this cell of the room
      int cx = 0, cy = 0, at;
      sscanf(getenv("CHEST"), "%d,%d", &cx, &cy);
      const int x = link_x_coord, y = link_y_coord;
      minigame_credits = 3, link_x_coord = (x & ~511) + cx * 8, link_y_coord = (y & ~511) + cy * 8 + 8;
      OpenMiniGameChest(&at);
      link_x_coord = x, link_y_coord = y;
    }
    if (getenv("ITEM") && i == 0) {  // what the chests of this room hold; without one in front of Link he gets it by hand
      uint8 *c = (uint8 *)kDungeonRoomChests;
      link_bigkey = 0xffff, minigame_credits = 3;
      for (int k = 0; k < 6; k++) if (dung_chest_locations[k]) printf("chest %d at %d,%d%s\n", k, (dung_chest_locations[k] & 0x7fff) / 2 % 64, (dung_chest_locations[k] & 0x7fff) / 2 / 64, dung_chest_locations[k] >= 0x8000 ? " lock" : "");
      for (int k = 0; k < kDungeonRoomChests_SIZE; k += 3) if (c[k + 1] & 0x80 && dungeon_room_index == strtol(getenv("ITEM"), NULL, 16)) printf("big %x: %x\n", (c[k] | c[k + 1] << 8) & 0x7fff, c[k + 2]);
      for (int k = 0; k < kDungeonRoomChests_SIZE; k += 3) if (((c[k] | c[k + 1] << 8) & 0x7fff) == dungeon_room_index) c[k + 2] = strtol(getenv("ITEM"), NULL, 16);
    }
    if (getenv("DROP")) {  // <ROM>: as if it had been dropped onto the window
      if (i == 2) Hd2dLanguage_Drop(getenv("DROP"));
      Hd2dLanguage_Frame(), SDL_Delay(16);
    }
    if (getenv("TEXT") && i == (getenv("LATER") ? atoi(getenv("LATER")) : 5)) dialogue_message_index = atoi(getenv("TEXT")), Main_ShowTextMessage();
    if (getenv("GIFT") && i == 4) item_receipt_method = 0, Link_ReceiveItem(strtol(getenv("GIFT"), NULL, 16), 0);
    if (getenv("BEHEAD") && i == atoi(getenv("BEHEAD"))) sprite_state[1] = sprite_state[2] = 0;  // Trinexx without its two heads
    if (getenv("FETCH") && i > 30 && main_module_index == 7 && submodule_index == 0)  // Link stands where the prize lies
      for (int k = 0; k < 10; k++) if (ancilla_type[k] == 0x29) {
        int dx = 0, dy = 0;
        sscanf(getenv("FETCH"), "%d,%d", &dx, &dy);
        link_x_coord = Ancilla_GetX(k) + dx, link_y_coord = Ancilla_GetY(k) + dy;
      }
    if (getenv("AT") && i == 5) {  // first Link takes some steps
      int dx = 0, dy = 0;
      sscanf(getenv("AT"), "%d,%d", &dx, &dy), link_x_coord += dx, link_y_coord += dy;
    }
    if (getenv("CUT") && i == 6) {  // starts a scene of the story: rescue, seal, or the number of an entrance that opens
      if (!strcmp(getenv("CUT"), "rescue")) {
        memset(aux_palette_buffer + 0x20, 0, sizeof(uint16) * 0x60), palette_filter_countdown = 0, darkening_or_lightening_screen = 0;
        memset(sprite_state, 0, 16), submodule_index = 0x18, subsubmodule_index = 0;
      } else if (!strcmp(getenv("CUT"), "mirror")) {
        last_light_vs_dark_world = overworld_screen_index & 0x40, submodule_index = 35, subsubmodule_index = 0, link_player_handler_state = 20;
      } else if (!strcmp(getenv("CUT"), "module")) {
        if (getenv("NOFAIRY")) for (int k = 0; k < 4; k++) link_bottle_info[k] = 2;
        main_module_index = atoi(getenv("MODULE")), submodule_index = getenv("SUB") ? atoi(getenv("SUB")) : 0, subsubmodule_index = 0, overworld_map_state = 0;
        if (main_module_index == 20) memset(g_ram + 0x20, 0, 0x60), INIDISP_copy = 0;
      } else if (!strcmp(getenv("CUT"), "seal")) {
        link_has_crystals = 0x7f, save_ow_event_info[0x43] &= ~0x20, link_state_bits = link_auxiliary_state = 0, AncillaAdd_GTCutscene();
      } else if (!strcmp(getenv("CUT"), "won")) memset(sprite_state, 0, 16), dung_savegame_state_bits |= 0x8000;  // the boss is gone and its heart taken, now the prize falls
      else if (!strcmp(getenv("CUT"), "ether")) EtherTablet_StartCutscene();
      else if (!strcmp(getenv("CUT"), "bombos")) BombosTablet_StartCutscene();
      else if (!strcmp(getenv("CUT"), "fire")) AncillaAdd_BombosSpell(25, 0);
      else if (!strcmp(getenv("CUT"), "byrna")) AncillaAdd_CaneOfByrnaInitSpark(0x30, 0);
      else if (!strcmp(getenv("CUT"), "boomerang")) { link_item_boomerang = getenv("BLUE") ? 1 : 2, link_direction_facing = getenv("FACE") ? atoi(getenv("FACE")) * 2 : 6, AncillaAdd_Boomerang(5, 0);
        for (int k = 0; k < 5; k++) if (ancilla_type[k] == 5) ancilla_aux_timer[k] = 1;  // it flies at once
      }
      else if (!strcmp(getenv("CUT"), "hook")) link_direction_facing = 0, AncillaAdd_Hookshot(0x1f, 3);
      else if (!strcmp(getenv("CUT"), "rod")) link_direction_facing = getenv("FACE") ? atoi(getenv("FACE")) : 0, AncillaAdd_FireRodShot(2, 1);
      else if (!strcmp(getenv("CUT"), "flippers")) link_item_flippers = 1;
      else if (!strcmp(getenv("CUT"), "lamp")) link_direction_facing = getenv("FACE") ? atoi(getenv("FACE")) : 2, AncillaAdd_LampFlame(0x2f, 2);
      else if (!strcmp(getenv("CUT"), "icerod")) link_direction_facing = 0, AncillaAdd_IceRodShot(0xb, 1);
      else if (!strcmp(getenv("CUT"), "bomb")) link_item_bombs = 9, AncillaAdd_Bomb(7, 1), ancilla_arr3[1] = ancilla_arr3[0] = 12;
      else if (!strcmp(getenv("CUT"), "bigbomb")) { const int k = AncillaAdd_SuperBombExplosion(0x3a, 0); if (k >= 0) Ancilla_SetX(k, link_x_coord - 30), Ancilla_SetY(k, link_y_coord + 20); }
      else if (!strcmp(getenv("CUT"), "pendants")) {  // the Master Sword is pulled
        for (int k = 15; k >= 0; k--)
          if (sprite_type[k] == 0x62 && sprite_state[k] == 9 && !sprite_subtype2[k]) {
            MasterSword_SpawnPendantProp(k, 9), MasterSword_SpawnPendantProp(k, 11), MasterSword_SpawnPendantProp(k, 15), MasterSword_SpawnLightWell(k);
            link_disable_sprite_damage = 1, link_direction_facing = 2, sprite_ai_state[k] = 1, sprite_delay_main[k] = 240;
            break;
          }
      } else if (!strcmp(getenv("CUT"), "silver")) link_item_bow = getenv("BLUE") ? 2 : 4, AncillaAdd_Arrow(9, 0, 2, link_x_coord, link_y_coord - 8);
      else if (!strcmp(getenv("CUT"), "hammer")) link_item_in_hand = 2, Ancilla_AddHitStars(22, 0);
      else if (!strcmp(getenv("CUT"), "powder")) AncillaAdd_MagicPowder(26, 0);
      else if (!strcmp(getenv("CUT"), "block")) { int k = AncillaAdd_SomariaBlock(0x2c, 1); if (k >= 0) AncillaAdd_ExplodingSomariaBlock(k); }
      else if (!strcmp(getenv("CUT"), "hit")) { for (int k = 0; k < 16; k++) if (sprite_state[k] == 9) sprite_hit_timer[k] = 40; repulsespark_x_lo = link_x_coord + 20, repulsespark_y_lo = link_y_coord + 4, repulsespark_timer = 5; }
      else if (!strcmp(getenv("CUT"), "foebomb")) { for (int k = 0; k < 16; k++) if (sprite_state[k] == 9) { sprite_type[k] = 0x4a, sprite_C[k] = 2, sprite_delay_aux1[k] = 31, Sprite_SetX(k, link_x_coord - 40), Sprite_SetY(k, link_y_coord); break; } }
      else if (!strcmp(getenv("CUT"), "kill")) { for (int k = 0; k < 16; k++) if (sprite_state[k] == 9 && (sprite_type[k] == 0x92 || sprite_type[k] == 0x88 || sprite_type[k] == 0xce || sprite_type[k] == 0x09)) sprite_state[k] = 4, sprite_A[k] = 0, sprite_delay_main[k] = 255, sprite_hit_timer[k] = 255; }
      else if (!strcmp(getenv("CUT"), "ball")) { for (int k = 0; k < 16; k++) if (sprite_state[k] == 9) { int j = Sprite_SpawnFireball(k); if (j >= 0) { Sprite_SetX(j, link_x_coord + 40), Sprite_SetY(j, link_y_coord - 10); sprite_x_vel[j] = -16, sprite_y_vel[j] = 0, sprite_delay_aux1[j] = 60; } break; } }
      else if (!strncmp(getenv("CUT"), "tree", 4)) {  // Link runs into a tree; treeac: with apples, tree79: with bees
        const int type = (int)strtol(getenv("CUT") + 4, NULL, 16);
        for (int k = 0; k < 16 && type; k++) if (sprite_state[k] == 9) { sprite_type[k] = type, sprite_ai_state[k] = 0, sprite_E[k] = 0, sprite_z[k] = 0, sprite_graphics[k] = 0, SpritePrep_LoadProperties(k), Sprite_SetX(k, link_x_coord), Sprite_SetY(k, link_y_coord - 24); break; }
        AncillaAdd_DashTremor(29, 1);
      }
      else if (!strcmp(getenv("CUT"), "ice")) AncillaAdd_EtherSpell(24, 0);
      else if (!strcmp(getenv("CUT"), "burn")) { for (int k = 0; k < 16; k++) if (sprite_state[k] == 9) sprite_state[k] = 7, sprite_delay_main[k] = 0x7f; }
      else if (!strcmp(getenv("CUT"), "quake")) AncillaAdd_QuakeSpell(28, 0);
      else if (!strcmp(getenv("CUT"), "skull")) FireRodShot_BecomeSkullWoodsFire(0);
      else if (!strcmp(getenv("CUT"), "cape")) {
        link_item_cape = 1, hud_cur_item = 19;
        current_item_y = current_item_active = 19, link_magic_power = 128, link_cape_mode = 1, cape_decrement_counter = 200, link_bunny_transform_timer = 20, AncillaAdd_CapePoof(35, 4);
      } else if (!strcmp(getenv("CUT"), "spin")) AncillaAdd_SpinAttackInitSpark(0x2a, 0, 0);
      else if (!strncmp(getenv("CUT"), "beam", 4)) link_sword_type = 2, link_health_current = link_health_capacity, link_direction_facing = atoi(getenv("CUT") + 4) * 2, AddSwordBeam(0);
      else if (!strcmp(getenv("CUT"), "vane")) link_x_coord = 504, link_y_coord = 1976, BG2HOFS_copy2 = BG1HOFS_copy2 = 384, BG2VOFS_copy2 = BG1VOFS_copy2 = 1864, submodule_index = 45, AncillaAdd_ExplodingWeatherVane(55, 0), weathervane_var2 = 12;
      else if (!strcmp(getenv("CUT"), "bird")) AncillaAdd_Duck_take_off(0x27, 4);
      else if (!strcmp(getenv("CUT"), "whirl")) submodule_index = 46, subsubmodule_index = 0;
      else trigger_special_entrance = atoi(getenv("CUT")), subsubmodule_index = 0, overworld_entrance_sequence_counter = 0;
    }
    if (getenv("SMASH") && !player_is_indoors && i >= 20 && i % atoi(getenv("SMASH")) == 0) {  // the nearest bush bursts, as when Link runs into it
      int best = 1 << 30, bx = 0, by = 0;
      for (int k = 0; k < 64 * 64; k++) {
        const int t = overworld_tileattr[k];
        if (getenv("STONES") ? t != 0x20f && t != 0x239 && t != 0x36 && t != 0x21b && t != 0x36d && t != 0x23b : t != 0x36 && t != 0x72a) continue;
        const int x = (k & 63) * 16 + overworld_offset_base_x * 8, y = (k >> 6) * 16 + overworld_offset_base_y, d = abs(x - link_x_coord) + abs(y - link_y_coord);
        if (d < best) best = d, bx = x, by = y;
      }
      if (best < 1 << 30) printf("frame %d: bush at %d,%d\n", i, bx, by), getenv("STONES") ? (void)0 : (void)Overworld_ToolAndTileInteraction(bx >> 3, by);
      if (best < 1 << 30 && getenv("STONES")) {
        const int pos = (((by - overworld_offset_base_y) >> 4) * 64 + ((bx - overworld_offset_base_x * 8) >> 4)) * 2;
        const int was = overworld_tileattr[pos >> 1], now = was == 0x21b ? 0xdcb : 0xdc7;
        for (int k = 0; k < (was == 0x36d || was == 0x23b ? 4 : 1); k++) {
          const int at = pos + (k & 1) * 2 + (k >> 1) * 128;
          overworld_tileattr[at >> 1] = now, Overworld_DrawMap16(at, now), nmi_load_bg_from_vram = 1;
        }
        printf("  it was %x\n", was);
      }
    }
    if (getenv("SMASH") && player_is_indoors && i >= 20 && i % atoi(getenv("SMASH")) == 0)  // the same with the next pot of the room
      for (int k = 0; k < 8192; k++) {
        const int a = dung_bg2_attr_table[k];
        if ((a & 0xf0) != 0x70 || (dung_replacement_tile_state[a & 0xf] & 0xf0f0) != 0x1010) continue;
        printf("frame %d: pot at %d,%d\n", i, k & 63, k >> 6);
        dung_misc_objs_index = (a & 0xf) * 2, RoomDraw_16x16Single(dung_misc_objs_index);
        break;
      }
    if (getenv("CAPEOFF") && i == atoi(getenv("CAPEOFF"))) Link_ForceUnequipCape();
    if (getenv("DARKW")) savegame_is_darkworld = 0x40, is_in_dark_world = 1;
    if (getenv("BTN3") && i >= 110) buttons = i < 125 ? strtol(getenv("BTN3"), NULL, 0) : i < 130 ? 0 : 0x100;  // walk with it, then throw it
    if (getenv("TAP")) buttons = i > 20 && (!getenv("TAPTO") || (i >= atoi(getenv("TAPTO")) && i < atoi(getenv("TAPTO")) + 4)) && (getenv("TAPTO") || i % 16 < 4) ? strtol(getenv("TAP"), NULL, 0) : 0;  // goes on in texts
    if (getenv("FACE") && i < 21) link_direction_facing = atoi(getenv("FACE")) * 2;  // 0 up, 1 down, 2 left, 3 right
    if (getenv("SWORD")) link_sword_type = atoi(getenv("SWORD"));
    if (getenv("WEAK")) link_health_current = 16;  // no beam
    if (getenv("RAM") && i == atoi(getenv("RAM")))  // the tree of the lumberjacks is rammed
      for (int k = 0; k < 16; k++) if (sprite_type[k] == 0x3b && sprite_graphics[k] == 2 && !sprite_ai_state[k]) sprite_z_vel[k] = 20, sprite_ai_state[k] = 1;
    if (getenv("CELLS") && i == frames - 1) {  // <file>: words and kinds of both layers of the room, as numbers
      FILE *f = fopen(getenv("CELLS"), "wb");
      const Hd2dScene *s = Hd2dScene_Capture();
      if (f) {
        fwrite(dung_bg2, 2, 4096, f), fwrite(dung_bg1, 2, 4096, f), fwrite(dung_bg2_attr_table, 1, 4096, f), fwrite(dung_bg1_attr_table, 1, 4096, f);
        fwrite(g_zenv.ppu->vram, 2, 0x8000, f), fwrite(g_zenv.ppu->cgram, 2, 256, f);
        for (int k = 0; k < 64 * 64; k++) fputc(s->attr[(s->rooms[0].y + (k >> 6)) * s->w + s->rooms[0].x + (k & 63)], f);
        fclose(f);
      }
      printf("room %x view %.0f,%.0f map %dx%d at %d,%d rooms %d tiles %x\n", dungeon_room_index, s->view_x, s->view_y, s->w, s->h, s->x0, s->y0, s->num_rooms, s->bg_tile_addr);
    }
    if (getenv("GANON") && !(i % 16)) {  // he loses strength all by himself, Link does not
      link_health_current = 160;
      for (int k = 0; k < 16; k++) if (sprite_type[k] == 0xd6 && sprite_state[k] == 9 && sprite_ai_state[k] && sprite_health[k] > 8) {
        if (!(i % 160)) printf("%d: state %d strength %d fire bowls %d at %d,%d link %d,%d\n", i, sprite_ai_state[k], sprite_health[k], byte_7E04C5, Sprite_GetX(k), Sprite_GetY(k), link_x_coord, link_y_coord);
        if (!(i % atoi(getenv("GANON")))) sprite_health[k] -= 8;
        if (sprite_ai_state[k] == 12 && sprite_delay_main[k] < 60 && getenv("FLOOR")) sprite_hit_timer[k] = 130;  // hit while he throws: he breaks the floor
      }
    }
    if (getenv("BLADE") && button_b_frames) printf("%d: step %d tip %d,%d at %d,%d\n", i + 1, button_b_frames, (int8)player_oam_x_offset, (int8)player_oam_y_offset, link_x_coord - BG2HOFS_copy2, link_y_coord - BG2VOFS_copy2);
    if (getenv("KEYS")) {  // <frame>:<buttons>,...: held for four frames each. With BOOT=1 and slot 0 the game starts anew, with saves/sram.dat
      if (!i && getenv("BOOT")) ZeldaReadSram();
      buttons = 0;
      for (const char *c = getenv("KEYS"); c && *c; c = strchr(c, ','), c = c ? c + 1 : NULL) {
        int at = 0, what = 0;
        if (sscanf(c, "%d:%x", &at, &what) == 2 && i >= at && i < at + 4) buttons = what;
      }
      g_then = -1;
    }
    if (!getenv("HOLD") || i < 3) ZeldaRunFrame(i >= 8 && g_then >= 0 && !getenv("TAP") ? g_then : buttons), Hd2dDrama_Frame(), g_film ? Hd2dSound_Frame() : (void)0;
    if (getenv("SEQ")) {  // that scene of the story before the title, as soon as it has begun
      static bool jumped;
      if (!jumped && main_module_index == 20 && attract_state == 5) jumped = true, attract_sequence = atoi(getenv("SEQ")), attract_state = 6, printf("story from %d\n", i);
    }
    // Only every n-th frame, for long scenes. A few frames before it too, for what grows slowly.
    if (getenv("EACH") && atoi(getenv("EACH")) - 1 - i % atoi(getenv("EACH")) > 3 && (i % 8)) continue;
    if (getenv("EACH") && i % atoi(getenv("EACH")) == atoi(getenv("EACH")) - 1 && i > 0) {
      char name[1024];
      snprintf(name, sizeof(name), "%s.%d.%d.ppm", getenv("SERIES"), i + 1, submodule_index);
      SavePicture(name, fbo, w, h);
      if (getenv("BOTH")) strcat(name, ".2d.ppm"), Hd2dDev_WritePpm(name, g_pix, 256, 224);
      if (getenv("M7MAP")) {
        static uint32 m[512 * 512];
        const Ppu *p = g_zenv.ppu;
        for (int q = 0; q < 512 * 512; q++) { const int x = q & 511, y = q >> 9, c = p->vram[((p->vram[(y >> 3) * 128 + (x >> 3)] & 255) * 64 + (y & 7) * 8 + (x & 7)) & 0x7fff] >> 8, v = p->cgram[c]; m[q] = (v & 31) << 19 | (v >> 5 & 31) << 11 | (v >> 10 & 31) << 3; }
        Hd2dDev_WritePpm(getenv("M7MAP"), m, 512, 512);
        int n7[256] = { 0 };
        for (int q = 0; q < 512 * 512; q++) { const int x = q & 511, y = q >> 9; n7[p->vram[((p->vram[(y >> 3) * 128 + (x >> 3)] & 255) * 64 + (y & 7) * 8 + (x & 7)) & 0x7fff] >> 8]++; }
        for (int q = 0; q < 256; q++) if (n7[q]) printf("%02x:%02x%02x%02x:%d ", q, (p->cgram[q] & 31) << 3, (p->cgram[q] >> 5 & 31) << 3, (p->cgram[q] >> 10 & 31) << 3, n7[q]);
        printf("\n");
      }
      if (getenv("LAYERS")) {
        const Hd2dStage *st = Hd2dStage_Capture();
        for (int k = 0; k < 4; k++) {
          snprintf(name, sizeof(name), "%s.%d.%d.l%d.ppm", getenv("SERIES"), i + 1, submodule_index, k);
          static uint32 bgr[256 * 224];
          for (int q = 0; q < 256 * 224; q++) { const uint32 c = st->kind && st->shown[k] && st->px[k][q] ? st->px[k][q] : 0xffff00ff; bgr[q] = (c & 0xff00) | (c & 255) << 16 | (c >> 16 & 255); }
          Hd2dDev_WritePpm(name, bgr, 256, 224);
        }
      }
      if (getenv("PPU")) printf("at %d: module %d.%d.%d story %d.%d mode %d blank %d bright %d screens %x/%x room %x bg2 %d,%d ok %d\n", i, main_module_index, submodule_index, subsubmodule_index, attract_sequence, attract_state, g_zenv.ppu->mode, g_zenv.ppu->forcedBlank, g_zenv.ppu->brightness, g_zenv.ppu->screenEnabled[0], g_zenv.ppu->screenEnabled[1], dungeon_room_index, BG2HOFS_copy, BG2VOFS_copy, Hd2dScene_Available());
    }
    ZeldaDrawPpuFrame((uint8 *)g_pix, 256 * 4, kPpuRenderFlags_NewRenderer | kPpuRenderFlags_NoSpriteLimits);
    glBindTexture(GL_TEXTURE_2D, tex[0]);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 256, 224, 0, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, g_pix);
    uint64 t = SDL_GetPerformanceCounter();
    if (getenv("FPS") && i == 0) Hd2d_ToggleFps();
    if (getenv("SETTINGS") && getenv("SETAT") && i == atoi(getenv("SETAT"))) {  // the same at this frame, with an x at the end to go on
      Hd2dSettings_Ask(), Hd2dSettings_Open();
      for (const char *c = getenv("SETTINGS"); *c; c++)
        Hd2dSettings_Key(*c == 'u' ? SDLK_UP : *c == 'd' ? SDLK_DOWN : *c == 'l' ? SDLK_LEFT : *c == 'r' ? SDLK_RIGHT : *c == 'e' ? SDLK_RETURN : *c == 'x' ? SDLK_ESCAPE : 0, 0);
    } else if (getenv("SETTINGS") && !getenv("SETAT") && i == frames - (getenv("AFTER") ? atoi(getenv("AFTER")) : 1)) {  // AFTER= pictures before the end: opened, and those keys pressed: u d l r e(nter) x(escape), other letters as they are after k
      Hd2dSettings_Ask(), Hd2dSettings_Open();
      for (const char *c = getenv("SETTINGS"); *c; c++)
        Hd2dSettings_Key(*c == 'u' ? SDLK_UP : *c == 'd' ? SDLK_DOWN : *c == 'l' ? SDLK_LEFT : *c == 'r' ? SDLK_RIGHT : *c == 'e' ? SDLK_RETURN : *c == 'x' ? SDLK_ESCAPE : *c == 'k' && c[1] ? *++c : 0, 0);
    }
    Hd2d_CountPicture();
    ok = Hd2d_Draw(tex[0], 256, 224, fbo, w, h);
    if (g_spots) SpotAfter();
    if (!ok && getenv("TOGGLE")) {  // the original picture as it is, without any filter
      static GLuint from;
      if (!from) glGenFramebuffers(1, &from);
      const int dw = h * 256 / 224;
      glBindFramebuffer(GL_FRAMEBUFFER, fbo), glDisable(GL_SCISSOR_TEST), glClearColor(0, 0, 0, 1), glClear(GL_COLOR_BUFFER_BIT);
      glBindFramebuffer(GL_READ_FRAMEBUFFER, from);
      glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex[0], 0);
      glBlitFramebuffer(0, 224, 256, 0, (w - dw) / 2, 0, (w - dw) / 2 + dw, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    } else if (!ok) { const int dw = IntMin(w, h * 256 / 224); Hd2d_DrawFlat(tex[0], 224, fbo, w, h, (w - dw) / 2, 0, dw, h); }
    if (g_film) FilmPicture(fbo, w, h, !getenv("SKIP") || i >= atoi(getenv("SKIP")));
    const double cpu = (SDL_GetPerformanceCounter() - t) * 1000.0 / SDL_GetPerformanceFrequency();
    glFinish();
    double ms = (SDL_GetPerformanceCounter() - t) * 1000.0 / SDL_GetPerformanceFrequency();
    drawn += ok;
    if (getenv("MS")) printf("ms %d %.2f %.2f\n", i, ms, cpu);
    if (getenv("PACE") && ms < 16) SDL_Delay(16 - (int)ms);  // as fast as the game is played, for what other threads have to finish in time
    if (getenv("TRACE")) printf("t %d m %d.%d area %x link %d,%d seen from %d,%d ms %.1f cpu %.1f\n", i, main_module_index, submodule_index, overworld_screen_index, link_x_coord, link_y_coord, (int16)BG2HOFS_copy2, (int16)BG2VOFS_copy2, ms, cpu);
    if (g_pairs) printf("m %d.%d.%d area %x room %x blank %d mode %d bri %d mos %d ", main_module_index, submodule_index, subsubmodule_index, overworld_screen_index, dungeon_room_index, g_zenv.ppu->forcedBlank, g_zenv.ppu->mode, g_zenv.ppu->brightness, MOSAIC_copy), printf("%d: link %d,%d z %d state %d aux %d low %d seen from %d,%d\n", i, link_x_coord, link_y_coord, (int16)link_z_coord, link_player_handler_state, link_auxiliary_state, link_is_on_lower_level, BG2HOFS_copy2, BG2VOFS_copy2);
    if (getenv("PPU") && i % IntMax(every, 1) == 0) {
      const Ppu *p = g_zenv.ppu;
      printf("frame %d: screens %x/%x math %x half %d sub %d addsub %d fixed %d %d %d clip %d prevent %d bg1 %d,%d iris %d hdma %x win %x\n", first + i, p->screenEnabled[0], p->screenEnabled[1], p->mathEnabled, p->halfColor, p->subtractColor, p->addSubscreen,
        p->fixedColorR, p->fixedColorG, p->fixedColorB, p->clipMode, p->preventMathMode, BG1HOFS_copy2, BG1VOFS_copy2, spotlight_var1, HDMAEN_copy, p->windowsel);
    }
    if (every && i % every == 0) {
      char name[1024];
      snprintf(name, sizeof(name), "%s/%06d_%d.ppm", out, first + i, ok);
      if (!ok) glBindFramebuffer(GL_FRAMEBUFFER, fbo), glClear(GL_COLOR_BUFFER_BIT);
      SavePicture(name, fbo, w, h);
      if (g_pairs) snprintf(name, sizeof(name), "%s/%06d_2d.ppm", out, first + i), Hd2dDev_WritePpm(name, g_pix, 256, 224);
    }
    if (ms > 14) printf("frame %d: %.1f ms\n", first + i, ms);
    if (i > 5) { total += ms; if (ms > worst) worst = ms; }
  }
  if (g_film) pclose(g_film), fclose(g_film_sound);
  if (!every) SavePicture(out, fbo, w, h);
  if (getenv("KEEP")) SaveLoadSlot(kSaveLoad_Save, atoi(getenv("KEEP")));  // a new saved state of this place
  if (getenv("ITEMS")) printf("bombos=%d ether=%d quake=%d sword=%d magic=%d ", link_item_bombos_medallion, link_item_ether_medallion, link_item_quake_medallion, link_sword_type, link_magic_power);
  if (getenv("PAL")) printf("palace %x ", BYTE(cur_palace_index_x2)); printf("drawn=%d/%d module=%d area=%x link=%d,%d avg %.2f ms worst %.2f ms gl error %x\n", drawn, frames, main_module_index, overworld_screen_index,
    link_x_coord, link_y_coord, total / IntMax(frames - 6, 1), worst, glGetError());
  if (getenv("COVER")) {
    const Hd2dScene *c = Hd2dScene_Capture();
    int at[256] = { 0 }, up[256] = { 0 };
    int words[1024] = { 0 }, first[1024];
    for (int i = c->w * c->h - 1; i >= 0; i--) if (c->attr[i] == 0x40 && c->from[i] >= 0) words[c->words[i] & 0x3ff]++, first[c->words[i] & 0x3ff] = c->from[i];
    for (int i = 0; i < 1024; i++) if (words[i]) printf("grass tile %x word %d times, first at %d,%d\n", i, words[i], first[i] % 512 * 8, first[i] / 512 * 8);
    for (int i = 0; i < 4096; i++) at[dung_bg2_attr_table[i]]++, up[dung_bg1_attr_table[i]]++;
    printf("room %x tag %d %d prop %d cover %d dark %d half %d figures %d deep %d/%d shallow %d/%d low %d\n", dungeon_room_index, dung_hdr_tag[0], dung_hdr_tag[1], dung_hdr_bg2_properties, c->cover_on, c->cover_dark, c->cover_half, c->cover_figures, at[8], up[8], at[9], up[9], at[0x1c]);
  }
  return !ok;
}

void Hd2dDev_Stats(double draw_ms, bool drawn) {
  static uint64 start;
  static int steps, frames;
  static double sum, worst;
  uint64 now = SDL_GetPerformanceCounter();
  if (!start) start = now;
  steps++;
  if (drawn) { frames++, sum += draw_ms; if (draw_ms > worst) worst = draw_ms; }
  double sec = (double)(now - start) / SDL_GetPerformanceFrequency();
  if (sec >= 1) {
    printf("speed %3.0f%%  %.1f pictures/s  drawing avg %.1f ms, worst %.1f ms\n", steps / sec / 60 * 100, frames / sec, sum / IntMax(frames, 1), worst);
    fflush(stdout);
    start = now, steps = frames = 0, sum = worst = 0;
  }
}

static int KeyThread(void *arg) {
  char *script = arg;
  for (char *tok = strtok(script, " "); tok; tok = strtok(NULL, " ")) {
    char *colon = strchr(tok, ':');
    int ms = colon ? atoi(colon + 1) : 80;
    if (colon) *colon = 0;
    if (strcmp(tok, "wait") != 0) {
      SDL_Event e = { 0 };
      bool alt = strncmp(tok, "Alt+", 4) == 0;
      if (alt) tok += 4;
      bool shift = strncmp(tok, "Shift+", 6) == 0;
      e.key.keysym.mod = (shift ? KMOD_LSHIFT : 0) | (alt ? KMOD_LALT : 0);
      e.key.keysym.sym = SDL_GetKeyFromName(shift ? tok + 6 : tok);
      printf("press %s%s\n", shift ? "Shift+" : "", SDL_GetKeyName(e.key.keysym.sym));
      fflush(stdout);
      e.type = SDL_KEYDOWN, SDL_PushEvent(&e);
      SDL_Delay(ms);
      e.type = SDL_KEYUP, SDL_PushEvent(&e);
    } else {
      SDL_Delay(ms);
    }
  }
  return 0;
}

void Hd2dDev_PressKeys(const char *script) {
  SDL_CreateThread(KeyThread, "keys", SDL_strdup(script));
}

int Hd2dDev_Main(int argc, char **argv) {
  SDL_setenv("HD2D_DEV", "1", 1);  // always the same time of day, unless TIME=<hour>
  const char *mode = argc ? argv[0] : "";
  if (!strcmp(mode, "cheats") && argc == 1) {  // the cheats follow the prefs, and nothing else
    int bad = 0;
    printf("loaded: life %d onehit %d magic %d bombs %d arrows %d rupees %d clip %d kill %d refill %d key %d\n",
      g_hd2d_prefs.cheat_life, g_hd2d_prefs.cheat_onehit, g_hd2d_prefs.cheat_magic, g_hd2d_prefs.cheat_bombs, g_hd2d_prefs.cheat_arrows, g_hd2d_prefs.cheat_rupees, g_hd2d_prefs.cheat_clip, g_hd2d_prefs.cheat_kill, g_hd2d_prefs.cheat_refill, g_hd2d_prefs.cheat_key);
    // the getters follow the prefs
    g_hd2d_prefs.cheat_life = g_hd2d_prefs.cheat_onehit = 0;
    if (Cheats_InfiniteLife() || Cheats_OneHitKill()) bad |= 1, printf("FAIL: getters on with the prefs off\n");
    g_hd2d_prefs.cheat_life = g_hd2d_prefs.cheat_onehit = 1;
    if (!Cheats_InfiniteLife() || !Cheats_OneHitKill()) bad |= 2, printf("FAIL: getters off with the prefs on\n");
    // the resources with the cheat come back at the end of the frame
    main_module_index = 7;  // the game runs: the cheats count
    link_magic_power = 10;
    Cheats_BeforeFrame();
    link_magic_power = 3;  // the frame used magic
    g_hd2d_prefs.cheat_magic = 0;
    Cheats_AfterFrame();
    if (link_magic_power != 3) bad |= 4, printf("FAIL: magic came back with the cheat off\n");
    g_hd2d_prefs.cheat_magic = 1;
    link_magic_power = 10;  // the start of a frame again
    Cheats_BeforeFrame();
    link_magic_power = 3;  // the frame used magic
    Cheats_AfterFrame();
    if (link_magic_power != 10) bad |= 8, printf("FAIL: magic did not come back (%d)\n", link_magic_power);
    // walk through walls off: it does not stay on from a quick save of before
    g_hd2d_prefs.cheat_clip = 0, cheatWalkThroughWalls = 1;
    Cheats_AfterFrame();
    if (cheatWalkThroughWalls != 0) bad |= 16, printf("FAIL: clip stayed on with the cheat off\n");
    g_hd2d_prefs.cheat_clip = 1, cheatWalkThroughWalls = 1;
    Cheats_AfterFrame();
    if (cheatWalkThroughWalls != 1) bad |= 32, printf("FAIL: clip did not stay on with the cheat on\n");
    // kill Link: once, and only in the game
    g_hd2d_prefs.cheat_kill = 1, link_health_current = 4;
    Cheats_RequestKill();
    if (!Cheats_TakeKill()) bad |= 64, printf("FAIL: the kill did not arrive\n");
    if (Cheats_TakeKill()) bad |= 128, printf("FAIL: the kill arrived twice\n");
    g_hd2d_prefs.cheat_kill = 0;
    Cheats_RequestKill();
    if (Cheats_TakeKill()) bad |= 256, printf("FAIL: the kill arrived with the cheat off\n");
    main_module_index = 0;  // outside the game: nothing is asked
    g_hd2d_prefs.cheat_kill = 1, link_health_current = 4;
    Cheats_RequestKill();
    if (Cheats_TakeKill()) bad |= 512, printf("FAIL: the kill arrived outside the game\n");
    // without hearts, nothing to kill
    main_module_index = 7, g_hd2d_prefs.cheat_kill = 1, link_health_current = 0;
    Cheats_RequestKill();
    if (Cheats_TakeKill()) bad |= 1024, printf("FAIL: the kill arrived without hearts\n");
    printf(bad ? "cheats FAIL %d\n" : "cheats ok\n", bad);
    return bad ? 1 : 0;
  }
  if (!strcmp(mode, "rewind") && argc == 3) {  // <frames> <steps>: el rewind llega al estado de antes
    int frames = atoi(argv[1]), steps = atoi(argv[2]);
    if (frames < 1 || steps < 1 || steps > frames) {
      printf("rewind: uso: rewind <frames> <steps>, con 1 <= steps <= frames\n");
      return 1;
    }
    SaveLoadSlot(kSaveLoad_Replay, 256);  // ref 0, como las herramientas de replay
    // correr hasta que el juego arranca
    int started = -1;
    for (int i = 0; i < 20000; i++) {
      ZeldaRunFrame(0);
      if ((main_module_index == 7 || main_module_index == 9 || main_module_index == 14) && animated_tile_data_src != 0) {
        started = i;
        break;
      }
    }
    if (started < 0) {
      printf("rewind FAIL: el juego no arranca en 20000 frames\n");
      return 1;
    }
    StateRecorder_StopReplay(&state_recorder);
    // asentarse, sin grabar: el juego entra en su paso
    for (int i = 0; i < 10; i++)
      ZeldaRunFrame(0);
    // grabar |frames| frames; el estado a alcanzar es el del frame |frames - steps|
    int at = frames - steps;
    ByteArray want;
    memset(&want, 0, sizeof(want));
    for (int i = 0; i < frames; i++) {
      ZeldaRunFrame(0);
      Rewind_Record();
      if (i == at)
        SaveSnesState(&saveFunc, &want);
    }
    // volver |steps| frames y comparar con el estado esperado
    int bad = 0;
    for (int i = 0; i < steps; i++)
      if (!Rewind_Step()) bad |= 1, printf("FAIL: el rewind paro antes en el step %d\n", i);
    ByteArray got;
    memset(&got, 0, sizeof(got));
    SaveSnesState(&saveFunc, &got);
    size_t n = want.size < got.size ? want.size : got.size;
    for (size_t i = 0; i < n; i++)
      if (want.data[i] != got.data[i]) {
        bad |= 2;
        printf("FAIL: el byte %d del estado SNES difiere (%02x, no %02x)\n", i, got.data[i], want.data[i]);
        break;
      }
    if (want.size != got.size)
      bad |= 4, printf("FAIL: el estado SNES tiene otro tamano (%d, no %d)\n", got.size, want.size);
    if (frames == steps + 1) {  // el frame mas viejo: no hay mas atras
      bool back = Rewind_Step();
      if (back) bad |= 8, printf("FAIL: el rewind volvio atras sin nada que grabar\n");
    }
    if (bad) printf("rewind FAIL %d\n", bad);
    else printf("rewind ok (ref 0, %d steps, frame %d)\n", steps, at);
    return bad ? 1 : 0;
  }
  if (!strcmp(mode, "scan") && argc == 5) {
    int frames = atoi(argv[2]), every = atoi(argv[3]), last = -1;
    char name[1024];
    SaveLoadSlot(kSaveLoad_Replay, 256 + atoi(argv[1]));
    for (int i = 0; i < frames; i++) {
      bool rep = ZeldaRunFrame(0);
      int key = main_module_index << 16 | (player_is_indoors ? dungeon_room_index | 0x8000 : overworld_screen_index);
      if (key != last)
        printf("frame %d module %d %s %x\n", i, main_module_index, player_is_indoors ? "room" : "area", player_is_indoors ? dungeon_room_index : overworld_screen_index);
      last = key;
      if (i % every == 0) { snprintf(name, sizeof(name), "%s/%06d.ppm", argv[4], i); Shot(name); }
      if (!rep && i > 10) { printf("replay ended at %d\n", i); break; }
    }
    return 0;
  }
  if (!strcmp(mode, "story") && argc == 2) {  // <ref>: when the scenes of the story happen in it, for FIRST= of pairs
    static const uint8 kWho[] = { 0xc1, 0x73, 0x76, 0x1a, 0x2e, 0x1d, 0xc8, 0x72, 0x16, 0x1b, 0x1e, 0xb6, 0xb5, 0xab, 0xe8, 0xe5, 0x75, 0xb4, 0x36, 0xc0, 0x37, 0x39, 0x40, 0xe9, 0x1f, 0x74, 0x7a };
    char last[256] = "", now[256];
    SaveLoadSlot(kSaveLoad_Replay, 256 + atoi(argv[1]));
    for (int i = 0; i < 400000; i++) {
      bool rep = ZeldaRunFrame(0);
      int n = snprintf(now, sizeof(now), "m %d", main_module_index);
      if (main_module_index == 14) n += snprintf(now + n, sizeof(now) - n, ".%d text %x", submodule_index, submodule_index == 2 ? dialogue_message_index : 0);
      else if (main_module_index == 7 || main_module_index == 9) n += snprintf(now + n, sizeof(now) - n, ".%d", submodule_index);
      n += snprintf(now + n, sizeof(now) - n, " %s %x", player_is_indoors ? "room" : "area", player_is_indoors ? dungeon_room_index : overworld_screen_index);
      if (link_player_handler_state >= 21 && link_player_handler_state != 23 && link_player_handler_state != 28) n += snprintf(now + n, sizeof(now) - n, " link%d", link_player_handler_state);
      for (int k = 0; k < 16; k++)
        if (sprite_state[k] >= 8 && memchr(kWho, sprite_type[k], sizeof(kWho))) n += snprintf(now + n, sizeof(now) - n, " %x:%d", sprite_type[k], sprite_ai_state[k]);
      for (int k = 0; k < 10; k++) if (ancilla_type[k] == 0x37 || ancilla_type[k] == 0x27) n += snprintf(now + n, sizeof(now) - n, " anc%x", ancilla_type[k]);
      if (strcmp(now, last)) printf("%d %s\n", i, now), strcpy(last, now);
      if (!rep && i > 10) { printf("%d end\n", i); break; }
    }
    return 0;
  }
  if (!strcmp(mode, "sound") && argc == 5) {  // <slot> <frames> <buttons> <out>: stereo, 44100 Hz, raw. PLAIN=1: as the game alone sounds
    static int16 buffer[735 * 2];
    FILE *f = fopen(argv[4], "wb");
    SaveLoadSlot(kSaveLoad_Load, atoi(argv[1]));
    g_hd2d_prefs.place_sound = !getenv("PLAIN");
    for (int i = 0; i < atoi(argv[2]); i++) {
      ZeldaRunFrame(i / 40 % 2 ? strtol(argv[3], NULL, 16) : 0), Hd2dSound_Frame();
      ZeldaRenderAudio(buffer, 735, 2), ZeldaDiscardUnusedAudioFrames();
      fwrite(buffer, 1, sizeof(buffer), f);
    }
    fclose(f);
    printf("%s %x tiles %d\n", player_is_indoors ? "room" : "area", player_is_indoors ? dungeon_room_index : overworld_screen_index, main_tile_theme_index);
    return 0;
  }
  if (!strcmp(mode, "why") && argc == 3) {  // <slot, or 256 + ref> <frames>: what makes the 3D view build the whole map again
    extern void Hd2dDev_Why(int frame, int module, int place);
    SaveLoadSlot(atoi(argv[1]) >= 256 ? kSaveLoad_Replay : kSaveLoad_Load, atoi(argv[1]));
    for (int i = 0; i < atoi(argv[2]); i++) {
      const bool rep = ZeldaRunFrame(0);
      if (!rep && atoi(argv[1]) >= 256 && i > 10) break;
      Hd2dDev_Why(i, main_module_index << 8 | submodule_index, player_is_indoors ? dungeon_room_index : overworld_screen_index);
    }
    return 0;
  }
  if (!strcmp(mode, "save") && (argc == 4 || argc == 5)) {
    SaveLoadSlot(kSaveLoad_Replay, 256 + atoi(argv[1]));
    for (int i = 0, n = atoi(argv[2]); i < n; i++) ZeldaRunFrame(0);
    PatchCommand('l');  // stop the replay, so that the state can be played
    if (argc == 5) link_item_gloves = atoi(argv[4]);
    PatchCommand('k');
    SaveLoadSlot(kSaveLoad_Save, atoi(argv[3]));
    return 0;
  }
  if (!strcmp(mode, "place") && argc == 5) {  // place <slot> <x> <y> <new slot>: Link stands somewhere else in the same area
    SaveLoadSlot(kSaveLoad_Load, atoi(argv[1]));
    ZeldaRunFrame(0);
    int dx = atoi(argv[2]) - link_x_coord, dy = atoi(argv[3]) - link_y_coord;
    link_x_coord += dx, link_y_coord += dy;
    BG2HOFS_copy2 += dx, BG2VOFS_copy2 += dy, BG1HOFS_copy2 += dx, BG1VOFS_copy2 += dy;
    camera_x_coord_scroll_low += dx, camera_x_coord_scroll_hi += dx, camera_y_coord_scroll_low += dy, camera_y_coord_scroll_hi += dy;
    for (int i = 0; i < 4; i++) ZeldaRunFrame(0);
    SaveLoadSlot(kSaveLoad_Save, atoi(argv[4]));
    return 0;
  }
  if (!strcmp(mode, "go") && argc == 5) {  // go <slot> <frames> <buttons> <new slot>: he walks on, then it is saved
    SaveLoadSlot(kSaveLoad_Load, atoi(argv[1]));
    for (int i = 0; i < atoi(argv[2]); i++) ZeldaRunFrame(strtol(argv[3], NULL, 16));
    SaveLoadSlot(kSaveLoad_Save, atoi(argv[4]));
    return 0;
  }
  if (!strcmp(mode, "burn") && argc == 3) {  // <slot in area 40> <new slot>: the beast of the skull woods has been burned
    SaveLoadSlot(kSaveLoad_Load, atoi(argv[1]));
    ZeldaRunFrame(0);
    if (overworld_screen_index != 0x40) return 1;
    subsubmodule_index = overworld_entrance_sequence_counter = 0;
    for (int i = 0; i < 100 && subsubmodule_index < 5; i++) {
      Overworld_AnimateEntrance_Skull();
      if (subsubmodule_index == 4 && overworld_entrance_sequence_counter == 11) { Overworld_AnimateEntrance_Skull(); break; }
    }
    main_module_index = 9, submodule_index = subsubmodule_index = 0, overworld_entrance_sequence_counter = 0, trigger_special_entrance = 0;
    for (int i = 0; i < 4; i++) ZeldaRunFrame(0);
    SaveLoadSlot(kSaveLoad_Save, atoi(argv[2]));
    return 0;
  }
  if (!strcmp(mode, "reveal") && argc == 3) {
    SaveLoadSlot(kSaveLoad_Load, atoi(argv[1]));
    ZeldaRunFrame(0);
    const uint8 *p = kOverworldSecrets + kOverworldSecrets_Offs[overworld_screen_index];
    for (; *(uint16 *)p != 0xffff; p += 3) {
      uint16 pos = *(uint16 *)p & 0x7fff;
      if (p[2] < 0x80) continue;
      printf("secret %x at %d,%d\n", p[2], (overworld_offset_base_x + (pos & 0x7f)) * 8, overworld_offset_base_y + (pos >> 7) * 16);
      if ((p[2] & 0xf) >> 1 == 2) {
        big_rock_starting_address = pos, door_open_closed_counter = 80;
        Overworld_DoMapUpdate32x32_B();
        // Link goes behind it, the camera follows by the same distance.
        int dx = (overworld_offset_base_x + (pos & 0x7f)) * 8 + 10 - link_x_coord, dy = overworld_offset_base_y + (pos >> 7) * 16 - 24 - link_y_coord;
        link_x_coord += dx, link_y_coord += dy;
        BG2HOFS_copy2 += dx, BG2VOFS_copy2 += dy, BG1HOFS_copy2 += dx, BG1VOFS_copy2 += dy;
        camera_x_coord_scroll_low += dx, camera_x_coord_scroll_hi += dx, camera_y_coord_scroll_low += dy, camera_y_coord_scroll_hi += dy;
        ZeldaRunFrame(0);
      }
    }
    SaveLoadSlot(kSaveLoad_Save, atoi(argv[2]));
    return 0;
  }
  if (!strcmp(mode, "wells") && argc == 2) {
    SaveLoadSlot(kSaveLoad_Load, atoi(argv[1]));
    ZeldaRunFrame(0);
    for (int i = 0; i < 0xea7; i++) {
      const uint16 *w = GetMap16toMap8Table() + i * 4;
      const uint8 *t = GetMap8toTileAttr();
      if ((i >= 0xda8 && i <= 0xdde) || i == 0x212 || (i >= 0x918 && i <= 0x91b)) printf("block %x: %02x %02x / %02x %02x\n", i, t[w[0] & 0x1ff], t[w[1] & 0x1ff], t[w[2] & 0x1ff], t[w[3] & 0x1ff]);
    }
    for (int scr = 0; scr < 0x70; scr++) {
      for (int overlay = 0; overlay < 2; overlay++) {
        overworld_screen_index = scr;
        Overworld_DecompressAndDrawOneQuadrant(dung_bg2, scr);
        if (overlay) Overworld_LoadEventOverlay();
        uint8 at[64][64];
        for (int i = 0; i < 64 * 64; i++)
          at[i >> 6][i & 63] = GetMap8toTileAttr()[GetMap16toMap8Table()[dung_bg2[(i >> 7) * 64 + (i >> 1 & 31)] * 4 + (i >> 5 & 2) + (i & 1)] & 0x1ff];
        for (int y = 0; y + 3 < 64; y++)
          for (int x = 0; x + 3 < 64; x++) {
            bool ok = at[y][x] == 2 && at[y][x + 1] == 2 && at[y][x + 2] == 2 && at[y][x + 3] == 2;
            for (int k = 1; k < 3; k++) ok &= at[y + k][x] == 2 && at[y + k][x + 3] == 2 && (at[y + k][x + 1] == 0 || at[y + k][x + 1] == 0x48) && (at[y + k][x + 2] == 0 || at[y + k][x + 2] == 0x48);
            const uint16 *m = &dung_bg2[(y >> 1) * 64 + (x >> 1)];
            if (ok) printf("screen %02x overlay %d cell %d,%d blocks %x %x %x %x below %02x %02x %02x %02x\n", scr, overlay, x, y, m[0], m[1], m[64], m[65], at[y + 3][x], at[y + 3][x + 1], at[y + 3][x + 2], at[y + 3][x + 3]);
          }
      }
    }
    return 0;
  }
  if (!strcmp(mode, "fly") && argc == 5) {
    // The game's own bird travel, started without playing the flute.
    int place = atoi(argv[3]), i;
    SaveLoadSlot(kSaveLoad_Replay, 256 + atoi(argv[1]));
    for (int n = atoi(argv[2]); n > 0; n--) ZeldaRunFrame(0);
    PatchCommand('l');
    for (i = 0; i < 600 && (main_module_index != 9 || submodule_index != 0); i++) ZeldaRunFrame(0);
    if (place >= 0) {
      if (overworld_screen_index >= 0x40 || main_module_index != 9) { printf("no bird here: module %d area %x\n", main_module_index, overworld_screen_index); return 1; }
      saved_module_for_menu = main_module_index, main_module_index = 14, submodule_index = 10;
      for (i = 0; i < 1200 && (main_module_index != 9 || submodule_index != 0); i++) {
        bool choose = main_module_index == 14 && overworld_map_state == 5;
        if (choose) birdtravel_var1[0] = place;
        ZeldaRunFrame(choose && some_menu_ctr == 0 && (i & 1) ? 0x100 : 0);
      }
      bool bird = true;
      for (i = 0; i < 900 && bird; i++) {
        ZeldaRunFrame(0);
        bird = false;
        for (int k = 0; k < 10; k++) bird |= ancilla_type[k] == 0x27;
      }
    }
    if (place < 0) link_item_gloves = 2, link_item_flippers = 1, link_item_flute = 3;
    for (i = 0; i < 30; i++) ZeldaRunFrame(0);
    for (int k = 0; k < 16; k++) {  // a calm landing: no enemies close by
      int dx = (sprite_x_lo[k] | sprite_x_hi[k] << 8) - link_x_coord, dy = (sprite_y_lo[k] | sprite_y_hi[k] << 8) - link_y_coord;
      if (!sprite_state[k] || dx * dx + dy * dy > 110 * 110) continue;
      bool enemy = (sprite_bump_damage[k] & 0xf) != 0 && sprite_health[k] != 0;
      printf("  sprite %02x at %d,%d damage %02x health %d%s\n", sprite_type[k], dx, dy, sprite_bump_damage[k], sprite_health[k], enemy ? " removed" : "");
      if (enemy) sprite_state[k] = 0;
    }
    link_health_current = link_health_capacity;
    link_magic_power = 0x80;
    printf("slot %s: module %d.%d area %02x link %d,%d hearts %d gloves %d flippers %d flute %d mirror %d sword %d boots %d\n", argv[4], main_module_index, submodule_index,
      overworld_screen_index, link_x_coord, link_y_coord, link_health_capacity / 8, link_item_gloves, link_item_flippers, link_item_flute, link_item_mirror, link_sword_type, link_item_boots);
    PatchCommand('k');
    SaveLoadSlot(kSaveLoad_Save, atoi(argv[4]));
    return 0;
  }
  if (!strcmp(mode, "land") && argc == 6) {  // <slot> <area> <x> <y> <new slot>: the bird brings Link to any place
    int area = strtol(argv[2], NULL, 16), x = atoi(argv[3]), y = atoi(argv[4]), i;
    SaveLoadSlot(kSaveLoad_Load, atoi(argv[1]));
    ZeldaRunFrame(0);
    if (main_module_index != 9 || (overworld_screen_index ^ area) & 0x40) { printf("no bird here\n"); return 1; }  // it stays in its world
    if (getenv("EVENT")) save_ow_event_info[area] |= strtol(getenv("EVENT"), NULL, 16);  // what has already happened there, 20: its entrance is open
    int ax = (area & 7) * 512, ay = (area >> 3 & 7) * 512, size = kOverworldMapIsSmall[area & 0x3f] ? 512 : 1024;
    int sx = IntMin(IntMax(x - 120 - ax, 0), size - 256) & ~15, sy = IntMin(IntMax(y - 94 - ay, 0), size - 240) & ~15;
    // Only the copy in memory: the first landing place becomes the wanted one.
    kBirdTravel_ScreenIndex[0] = area, kBirdTravel_LinkXCoord[0] = x, kBirdTravel_LinkYCoord[0] = y;
    kBirdTravel_ScrollX[0] = ax + sx, kBirdTravel_ScrollY[0] = ay + sy;
    kBirdTravel_CameraXScroll[0] = ax + sx + 133, kBirdTravel_CameraYScroll[0] = ay + sy + 109;
    kBirdTravel_Map16LoadSrcOff[0] = sy >> 4 << 7 | sx >> 4 << 1, kBirdTravel_Unk1[0] = kBirdTravel_Unk3[0] = 0;
    saved_module_for_menu = main_module_index, main_module_index = 14, submodule_index = 10;
    for (i = 0; i < 1200 && (main_module_index != 9 || submodule_index != 0); i++) {
      bool choose = main_module_index == 14 && overworld_map_state == 5;
      if (choose) birdtravel_var1[0] = 0;
      ZeldaRunFrame(choose && some_menu_ctr == 0 && (i & 1) ? 0x100 : 0);
    }
    bool bird = true;
    for (i = 0; i < 900 && bird; i++) {
      ZeldaRunFrame(0);
      bird = false;
      for (int k = 0; k < 10; k++) bird |= ancilla_type[k] == 0x27;
    }
    for (i = 0; i < 30; i++) ZeldaRunFrame(0);
    for (int k = 0; k < 16; k++) {  // a calm landing: no enemies close by
      int dx = (sprite_x_lo[k] | sprite_x_hi[k] << 8) - link_x_coord, dy = (sprite_y_lo[k] | sprite_y_hi[k] << 8) - link_y_coord;
      if (sprite_type[k] != 0x57 && sprite_state[k] && dx * dx + dy * dy <= 110 * 110 && (sprite_bump_damage[k] & 0xf) != 0 && sprite_health[k] != 0) sprite_state[k] = 0;
    }
    link_health_current = link_health_capacity, link_magic_power = 0x80, countdown_for_blink = 0;
    printf("slot %s: module %d.%d area %02x link %d,%d wanted %d,%d scroll %d,%d\n", argv[5], main_module_index, submodule_index, overworld_screen_index, link_x_coord, link_y_coord, x, y, BG2HOFS_copy2, BG2VOFS_copy2);
    // can Link walk from here?
    int x1 = link_x_coord, y1 = link_y_coord;
    PatchCommand('k');
    SaveLoadSlot(kSaveLoad_Save, atoi(argv[5]));
    for (i = 0; i < 4; i++) {
      int x0 = link_x_coord, y0 = link_y_coord;
      for (int n = 0; n < 24; n++) ZeldaRunFrame(1 << (4 + i));
      printf("  walk %d: %d,%d\n", i, link_x_coord - x0, link_y_coord - y0);
    }
    return main_module_index != 9 || abs(x1 - x) > 16 || abs(y1 - y) > 24;
  }
  if (!strcmp(mode, "seams") && argc == 2) {  // <slot>: is the ground the same from both sides of all borders?
    extern void Hd2dDev_Seams(int half);
    g_seamless_wanted = true;
    SaveLoadSlot(kSaveLoad_Load, atoi(argv[1]));
    for (int i = 0; i < 4; i++) ZeldaRunFrame(0);
    Hd2dDev_Seams(overworld_screen_index & 0x40);
    return 0;
  }
  if (!strcmp(mode, "borders") && argc == 2) {  // <slot>: over all borders of the overworld at all places. Nothing may stop, jump, or be another than if Link had come by bird
    static uint8 ram[0x20000];
    static uint16 vram[0x8000], map[64 * 64], colours[256];
    int tried = 0, over = 0, bad = 0;
    double worst = 0;
    g_seamless_wanted = true;
    SaveLoadSlot(kSaveLoad_Load, atoi(argv[1]));
    for (int i = 0; i < 4; i++) ZeldaRunFrame(0);
    const int half = getenv("DARKW") ? 0x40 : overworld_screen_index & 0x40;
    static uint8 start[0x20000];
    static uint16 start_vram[0x8000];
    memcpy(start, g_ram, sizeof(start)), memcpy(start_vram, g_zenv.vram, sizeof(start_vram));
    for (int area = 0; area < 0x40; area++) {
      if (Seamless_AreaAt((area & 7) * 512, (area >> 3) * 512) != area) continue;
      if (getenv("AREA") && strtol(getenv("AREA"), NULL, 16) != area) continue;
      const int size = kOverworldMapIsSmall[area] ? 512 : 1024, left = (area & 7) * 512, top = (area >> 3) * 512;
      for (int way = 0; way < 4; way++) {
        int last_to = -1;
        for (int at = 8; at < size; at += 8) {
          // Link's body is 16 pixels wide, his feet lie from 8 to 24 below his place
          const int x = way == 2 ? left + 8 : way == 3 ? left + size - 24 : left + at - 8, y = way == 0 ? top : way == 1 ? top + size - 32 : top + at - 16;
          const int nx = x + (way == 3 ? 40 : way == 2 ? -40 : 0), ny = y + (way == 1 ? 40 : way == 0 ? -40 : 0), to = Seamless_AreaAt(nx + 8, ny + 16);
          if (to < 0) continue;
          memcpy(g_ram, start, sizeof(start)), memcpy(g_zenv.vram, start_vram, sizeof(start_vram));
          Seamless_Forget(), Hd2dFar_Forget();
          g_look_x = x, g_look_y = y;
          GoToArea(half | area);
          Overworld_HandleOverlaysAndBombDoors();
          bool free = true;
          for (int k = -8; k <= 48 && free; k += 8)
            for (int c = 0; c < 4; c++) {
              const int tx = x + (c & 1) * 15 + (way == 3 ? k : way == 2 ? -k : 0), ty = y + 8 + (c >> 1) * 15 + (way == 1 ? k : way == 0 ? -k : 0);
              const uint8 t = Overworld_GetTileAttributeAtLocation(tx >> 3, ty);
              free &= t == 0 || t == 0x40 || t == 0x48;
            }
          if (!free) continue;
          tried++;
          link_player_handler_state = 0, link_is_in_deep_water = 0, link_z_coord = 0xffff, link_incapacitated_timer = 0, link_direction_facing = way * 2, link_is_bunny = 0, link_is_bunny_mirror = 0;
          link_state_bits = 0, link_is_running = 0, link_picking_throw_state = 0, countdown_for_blink = 255;
          for (int i = 0, seen = -1; i < 900 && (i < 4 || seen != (BG2HOFS_copy2 << 16 | BG2VOFS_copy2)); i++) seen = BG2HOFS_copy2 << 16 | BG2VOFS_copy2, countdown_for_blink = 255, link_disable_sprite_damage = 1, ZeldaRunFrame(0);  // until the camera has found him
          int px = link_x_coord, py = link_y_coord, cx = (int16)BG2HOFS_copy2, cy = (int16)BG2VOFS_copy2, moved = 0, i = 0, still = 0;
          const char *why = NULL;
          for (; i < 70 && !why && moved < 44; i++) {
            const uint64 t0 = SDL_GetPerformanceCounter();
            countdown_for_blink = 255, link_disable_sprite_damage = 1, ZeldaRunFrame(1 << (4 + way));
            const double ms = (SDL_GetPerformanceCounter() - t0) * 1000.0 / SDL_GetPerformanceFrequency();
            if (ms > worst) worst = ms;
            const int dx = link_x_coord - px, dy = link_y_coord - py, dcx = (int16)BG2HOFS_copy2 - cx, dcy = (int16)BG2VOFS_copy2 - cy;
            if (main_module_index != 9 || submodule_index) why = "the game stops";
            else if (abs(dx) > 2 || abs(dy) > 2) why = "he jumps";
            else if (abs(dcx) > 3 || abs(dcy) > 3) why = "the camera jumps";
            still = dx || dy ? 0 : still + 1;
            if (still > 8) break;
            px += dx, py += dy, cx += dcx, cy += dcy, moved += abs(dx) + abs(dy);
          }
          const int now = Seamless_AreaAt(link_x_coord + 8, (int16)link_y_coord + 16);
          if (!why && still > 8) why = "he is stuck";
          if (!why && now != (overworld_screen_index & 63)) why = "wrong area";
          if (!why && getenv("LIST") && now != last_to) printf("%02x to %02x: %d %d %d\n", area, now, x, y, way);
          if (!why) over++;
          if (!why && now != last_to && now != area) {  // the same as on the usual way?
            last_to = now;
            memcpy(ram, g_ram, sizeof(ram)), memcpy(vram, g_zenv.vram, sizeof(vram)), memcpy(map, dung_bg2, sizeof(map)), memcpy(colours, aux_palette_buffer, sizeof(colours));
            GoToArea(half | now);
            Overworld_HandleOverlaysAndBombDoors();
            const int n = overworld_area_is_big ? 64 : 32;
            int maps = 0, tiles = 0, figures = 0, tints = 0;
            for (int q = 0; q < 64 * 64; q++) if ((q & 63) < n && q >> 6 < n) maps += map[q] != dung_bg2[q];
            for (int q = 0x2000; q < 0x4000; q++) tiles += (area == 5 || now == 5 || (unsigned)(q - 0x3c00) >= 0x200) && vram[q] != g_zenv.vram[q];
            for (int q = 0x5000; q < 0x6000; q++) figures += vram[q] != g_zenv.vram[q];
            for (int q = 0; q < 256; q++) tints += q % 16 && colours[q] != aux_palette_buffer[q];
            if (maps || tiles || figures || tints) printf("%02x to %02x: different map %d tiles %d figures %d colours %d\n", area, now, maps, tiles, figures, tints);
            memcpy(g_ram, ram, sizeof(ram)), memcpy(g_zenv.vram, vram, sizeof(vram));
          }
          if (why) bad++, printf("%02x to %02x at %d,%d going %d: %s, step %d, now %d,%d in %02x, module %d.%d\n", area, to, x, y, way, why, i, link_x_coord, link_y_coord, overworld_screen_index, main_module_index, submodule_index);
        }
      }
    }
    printf("%d places, %d without trouble, %d with, slowest step %.1f ms\n", tried, over, bad, worst);
    return 0;
  }
  if (!strcmp(mode, "far") && argc == 3) {  // <slot> <progress>: enemies beyond the 2D picture in all areas; the game must not notice
    static uint8 ram[0x20000], vram[0x10000], sram[8192];
    int places = 0, bad = 0, most = 0, most_area = 0, waiting = 0, busy = 0;
    double worst = 0;
    for (int area = 0; area < 0x80; area++) {
      if ((!kOverworldMapIsSmall[area & 63] && !strchr("\x03\x05\x18\x1b\x1e\x30\x35", area & 63))) continue;
      SaveLoadSlot(kSaveLoad_Load, atoi(argv[1]));
      ZeldaRunFrame(0);
      g_look_x = 0;
      GoToArea(area);
      sram_progress_indicator = atoi(argv[2]);
      Sprite_ReloadAll_Overworld();
      const int size = kOverworldMapIsSmall[area & 63] ? 512 : 1024;
      for (int y = 0; y <= size - 224; y += 96) {
        for (int x = 0; x <= size - 256; x += 128) {
          BG2HOFS_copy2 = (area & 7) * 512 + x, BG2VOFS_copy2 = (area >> 3 & 7) * 512 + y;
          Sprite_ReloadAll_Overworld();
          Hd2dFar_SetView(NULL);
          int before = Hd2dScene_Capture()->num_parts, live = 0;
          for (int k = 0; k < 16; k++) live += sprite_state[k] != 0;
          Hd2dRect r = { BG2HOFS_copy2 - 110, BG2VOFS_copy2 - 90, BG2HOFS_copy2 + 366, BG2VOFS_copy2 + 240 };
          Hd2dFar_SetView(&r);
          memcpy(ram, g_ram, sizeof(ram)), memcpy(vram, g_zenv.vram, sizeof(vram)), memcpy(sram, g_zenv.sram, sizeof(sram));
          uint64 t = SDL_GetPerformanceCounter();
          int parts = Hd2dScene_Capture()->num_parts;
          double ms = (SDL_GetPerformanceCounter() - t) * 1000.0 / SDL_GetPerformanceFrequency();
          if (ms > worst) worst = ms;
          bool same = !memcmp(ram, g_ram, sizeof(ram)) && !memcmp(vram, g_zenv.vram, sizeof(vram)) && !memcmp(sram, g_zenv.sram, sizeof(sram));
          places++, bad += !same, waiting += parts > before, busy += live >= 13;
          if (parts > most) most = parts, most_area = area;
        }
      }
    }
    printf("places %d changed %d with more figures %d, 13 or more sprites %d, most parts %d in %02x, worst %.2f ms\n", places, bad, waiting, busy, most, most_area, worst);
    return bad != 0;
  }
  if (!strcmp(mode, "farin") && argc == 4) {  // <slot> <first entrance> <last>: the same inside; the game must not notice
    static uint8 ram[0x20000], vram[0x10000], sram[8192];
    int places = 0, bad = 0, more = 0;
    for (int e = atoi(argv[2]); e <= atoi(argv[3]); e++) {
      SaveLoadSlot(kSaveLoad_Load, atoi(argv[1]));
      ZeldaRunFrame(0);
      GoInside(e);
      if (main_module_index != 7 || !player_is_indoors) continue;
      const int x0 = BG2HOFS_copy2 & ~511, y0 = BG2VOFS_copy2 & ~511;
      for (int y = 0; y <= 288; y += 96)
        for (int x = 0; x <= 256; x += 128) {
          BG2HOFS_copy2 = x0 + x, BG2VOFS_copy2 = y0 + y;
          Hd2dFar_SetView(NULL);
          int before = Hd2dScene_Capture()->num_parts;
          Hd2dRect r = { BG2HOFS_copy2 - 110, BG2VOFS_copy2 - 90, BG2HOFS_copy2 + 366, BG2VOFS_copy2 + 240 };
          Hd2dFar_SetView(&r);
          memcpy(ram, g_ram, sizeof(ram)), memcpy(vram, g_zenv.vram, sizeof(vram)), memcpy(sram, g_zenv.sram, sizeof(sram));
          int parts = Hd2dScene_Capture()->num_parts;
          bool same = !memcmp(ram, g_ram, sizeof(ram)) && !memcmp(vram, g_zenv.vram, sizeof(vram)) && !memcmp(sram, g_zenv.sram, sizeof(sram));
          if (!same) printf("  entrance %d room %x changed\n", e, dungeon_room_index);
          places++, bad += !same, more += parts > before;
        }
    }
    printf("places %d changed %d with more figures %d\n", places, bad, more);
    return bad != 0;
  }
  if (!strcmp(mode, "popin") && argc == 5) {  // <slot> <frames> <seed> <0|1>: how often figures appear in the middle of the 3D picture
    static float old[1024][2];
    int num_old = 0, pops = 0, buttons = 0, crowd = 0, seen = 0, still = 0, waiting = 0;
    unsigned seed = atoi(argv[3]) * 7919 + 1;
    bool far = atoi(argv[4]);
    SaveLoadSlot(kSaveLoad_Load, atoi(argv[1]));
    int area = -1;
    if (getenv("ENTER")) ZeldaRunFrame(0), GoInside(atoi(getenv("ENTER")));  // behind an entrance
    for (int i = 0; i < atoi(argv[2]); i++) {
      if (i % 50 == 0) seed = seed * 1103515245 + 12345, buttons = (int[]){ 0x10, 0x20, 0x40, 0x80, 0x50, 0x90, 0x60, 0xa0 }[seed >> 16 & 7];
      link_health_current = link_health_capacity;
      Hd2dRect r = { BG2HOFS_copy2 + 128 - 215, BG2VOFS_copy2 + 112 - 185, BG2HOFS_copy2 + 128 + 215, BG2VOFS_copy2 + 112 + 114 };
      Hd2dFar_SetView(far ? &r : NULL);
      ZeldaRunFrame(buttons);
      const Hd2dScene *s = Hd2dScene_Capture();
      const int place = player_is_indoors ? 0x1000 + dungeon_room_index : overworld_screen_index;
      bool calm = s->valid && (main_module_index == 9 || main_module_index == 7) && submodule_index == 0 && area == place;
      area = submodule_index == 0 ? place : -1;
      int n = 0, live = 0;
      for (int k = 0; calm && k < 16; k++) {  // enemies in the 3D picture, and those among them that the game keeps still
        const int x = Sprite_GetX(k), y = Sprite_GetY(k);
        if (sprite_state[k] == 9 && x > r.x0 && x < r.x1 - 16 && y > r.y0 && y < r.y1 - 16) {
          seen++, still += sprite_pause[k] != 0;
          for (int j = 0, hit = 0; getenv("WHO") && sprite_pause[k] && j < s->num_parts && !hit; j++)
            if (s->parts[j].figure >= 0 && (s->parts[j].figure & 31) == k && (s->parts[j].figure >> 5 & 7) == kHd2dOwner_Sprite) hit = 1, printf("  drawn but still: %d type %02x\n", i, sprite_type[k]);
          if (getenv("WHO") && sprite_pause[k] && i % 100 == 0) printf("  still %d: %d type %02x at %d,%d room %x\n", i, k, sprite_type[k], x, y, dungeon_room_index);
        }
      }
      for (int h = 0; calm && !player_is_indoors && h < 0x1000; h++) {
        const int x = ((h & 0xf) << 4 | (h >> 8 & 3) << 8) + (sprcoll_x_base & 0xff00), y = ((h & 0xf0) | (h >> 10) << 8) + (sprcoll_y_base & 0xff00);
        if (sprite_where_in_overworld[h] && sprite_where_in_overworld[h] < 0xf4 && !(overworld_sprite_was_loaded[h >> 3] & 0x80 >> (h & 7)) && !Hd2dFar_Waits(h) && x > r.x0 && x < r.x1 - 16 && y > r.y0 && y < r.y1 - 16) {
          waiting++;
          if (getenv("WHO") && i % 20 == 0) printf("  waiting %d: home %x type %02x at %d,%d camera %d,%d area %x live %d\n", i, h, sprite_where_in_overworld[h] - 1, x, y, BG2HOFS_copy2, BG2VOFS_copy2, overworld_screen_index, live);
        }
      }
      for (int k = 0; k < 16; k++) live += sprite_state[k] != 0;
      if (live > crowd) crowd = live;
      float last_x = -999, last_y = -999;
      for (int j = 0; s->valid && j < s->num_parts; j++) {
        const Hd2dPart *p = &s->parts[j];
        bool found = false;
        for (int o = 0; o < num_old && !found; o++) found = fabsf(old[o][0] - p->x) < 28 && fabsf(old[o][1] - p->y) < 28;
        if (calm && !found && p->x > r.x0 + 30 && p->x < r.x1 - 40 && p->y > r.y0 + 30 && p->y < r.y1 - 40 && fabsf(p->x - link_x_coord) + fabsf(p->y - link_y_coord) > 60 &&
            (fabsf(p->x - last_x) > 32 || fabsf(p->y - last_y) > 32)) {
          pops++, last_x = p->x, last_y = p->y;
          if (far) printf("  frame %d area %02x: tile %02x at %d,%d from the 2D corner\n", i, area, p->tile, (int)p->x - BG2HOFS_copy2, (int)p->y - BG2VOFS_copy2);
        }
      }
      for (int j = 0; s->valid && j < s->num_parts; j++) old[n][0] = s->parts[j].x, old[n++][1] = s->parts[j].y;
      num_old = n;
    }
    printf("slot %s seed %s far %d: appeared %d, most sprites at once %d, link %d,%d, seen %d still %d waiting %d\n", argv[1], argv[3], far, pops, crowd, link_x_coord, link_y_coord, seen, still, waiting);
    return 0;
  }
  if (!strcmp(mode, "swap") && argc == 5) {  // <slot> <old type> <new type> <new slot>: exchange sprites for a test
    SaveLoadSlot(kSaveLoad_Load, atoi(argv[1]));
    ZeldaRunFrame(0);
    for (int k = 0; k < 16; k++)
      if (sprite_type[k] == strtol(argv[2], NULL, 16)) sprite_type[k] = strtol(argv[3], NULL, 16);
    SaveLoadSlot(kSaveLoad_Save, atoi(argv[4]));
    return 0;
  }
  if (!strcmp(mode, "blocks") && argc >= 3) {  // blocks that share a tile with one of the given blocks, and where they are
    SaveLoadSlot(kSaveLoad_Load, atoi(argv[1]));
    ZeldaRunFrame(0);
    static uint16 uses[0x1000][128];
    for (int scr = 0; scr < 128; scr++) {
      Overworld_DecompressAndDrawOneQuadrant(dung_bg2, scr);
      for (int i = 0; i < 1024; i++) uses[dung_bg2[(i >> 5) * 64 + (i & 31)] & 0xfff][scr]++;
    }
    const uint16 *m = GetMap16toMap8Table();
    for (int j = 2; j < argc; j++) {
      int b = strtol(argv[j], NULL, 16);
      printf("== block %x\n", b);
      for (int i = 0; i < 0xea7; i++) {
        int same = 0, total = 0;
        for (int k = 0; k < 4; k++) {
          bool hit = false;
          for (int q = 0; q < 4; q++) hit |= (m[i * 4 + k] & 0x3ff) == (m[b * 4 + q] & 0x3ff);
          same += hit;
        }
        for (int scr = 0; scr < 128; scr++) total += uses[i][scr];
        if (!same || !total) continue;
        printf("  %x: %04x %04x %04x %04x attr %02x %02x %02x %02x, %d uses on", i, m[i * 4], m[i * 4 + 1], m[i * 4 + 2], m[i * 4 + 3], GetMap8toTileAttr()[m[i * 4] & 0x1ff],
          GetMap8toTileAttr()[m[i * 4 + 1] & 0x1ff], GetMap8toTileAttr()[m[i * 4 + 2] & 0x1ff], GetMap8toTileAttr()[m[i * 4 + 3] & 0x1ff], total);
        for (int scr = 0, n = 0; scr < 128 && n < 12; scr++) if (uses[i][scr]) printf(" %02x", scr), n++;
        printf("\n");
      }
    }
    return 0;
  }
  if (!strcmp(mode, "sheet") && argc >= 4) {  // draw the given blocks side by side with the graphics of a saved state
    SaveLoadSlot(kSaveLoad_Load, atoi(argv[1]));
    ZeldaRunFrame(0);
    Shot("/dev/null");
    int cnt = argc - 3, w = cnt * 18;
    uint32 *px = calloc(w * 16, 4);
    const Ppu *ppu = g_zenv.ppu;
    for (int j = 0; j < cnt; j++) {
      const uint16 *m = GetMap16toMap8Table() + strtol(argv[3 + j], NULL, 16) * 4;
      for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
          uint16 t = m[(y >> 3) * 2 + (x >> 3)];
          const uint16 *src = &ppu->vram[(ppu->bgLayer[1].tileAdr + (t & 0x3ff) * 16 + (t & 0x8000 ? 7 - (y & 7) : y & 7)) & 0x7fff];
          int b = t & 0x4000 ? x & 7 : 7 - (x & 7);
          int p = (src[0] >> b & 1) | (src[0] >> (b + 8) & 1) << 1 | (src[8] >> b & 1) << 2 | (src[8] >> (b + 8) & 1) << 3;
          px[y * w + j * 18 + x] = p ? Color(ppu->cgram[(t >> 10 & 7) * 16 + p]) : 0xff00ff;
        }
      }
    }
    Hd2dDev_WritePpm(argv[2], px, w, 16);
    return 0;
  }
  if (!strcmp(mode, "levels") && argc == 3) {  // <slot> <folder>: the ground heights of every area
    SaveLoadSlot(kSaveLoad_Load, atoi(argv[1]));
    ZeldaRunFrame(0);
    bool done[128] = { 0 };
    for (int scr = 0; scr < 128; scr++) {
      if (done[scr]) continue;
      bool big = !kOverworldMapIsSmall[scr & 63];
      for (int k = 0; k < (big ? 4 : 1); k++) done[(scr + (k >> 1) * 8 + (k & 1)) & 127] = true;
      char name[1024];
      snprintf(name, sizeof(name), "%s/%02x.ground", argv[2], scr);
      const Hd2dScene *sc = Hd2dScene_CaptureArea(scr, big);
      Hd2d_DumpGround(sc, name);
      snprintf(name, sizeof(name), "%s/%02x.words", argv[2], scr);  // the drawing: one tilemap word for each cell
      FILE *f = fopen(name, "wb");
      if (f) fwrite(sc->words, 2, sc->w * sc->h, f), fclose(f);
    }
    return 0;
  }
  if (!strcmp(mode, "map") && argc == 4) {
    SaveLoadSlot(kSaveLoad_Load, atoi(argv[1]));
    if (getenv("AREA")) GoToArea(strtol(getenv("AREA"), NULL, 16));  // another area
    ZeldaRunFrame(0);
    Shot("/dev/null");
    DumpMap(argv[2], argv[3]);
    char name[1024];
    snprintf(name, sizeof(name), "%s.ground", argv[2]);
    Hd2d_DumpGround(Hd2dScene_Capture(), name);
    return 0;
  }
  if (!strcmp(mode, "flat") && argc == 4) {  // <slot> <frames> <out>: the original 2D picture
    SaveLoadSlot(kSaveLoad_Load, atoi(argv[1]));
    for (int i = atoi(argv[2]); i > 0; i--) ZeldaRunFrame(0);
    printf("area %02x link %d %d inside %d room %x colour 0 %04x bg1 %d %d bg2 %d %d\n", overworld_screen_index, link_x_coord, link_y_coord, player_is_indoors, dungeon_room_index, g_zenv.ppu->cgram[0], BG1HOFS_copy2, BG1VOFS_copy2, BG2HOFS_copy2, BG2VOFS_copy2);
    Shot(argv[3]);
    return 0;
  }
  if (!strcmp(mode, "flatview") && argc == 6) {  // <slot> <area> <x> <y> <out>: the original 2D picture of any place
    SaveLoadSlot(kSaveLoad_Load, atoi(argv[1]));
    g_look_x = atoi(argv[3]), g_look_y = atoi(argv[4]);
    GoToArea(strtol(argv[2], NULL, 16));
    for (int i = 0; i < 3; i++) ZeldaRunFrame(0);
    Shot(argv[5]);
    printf("colour 0 %04x, screens %x/%x, math %x half %d sub %d add %d fixed %d %d %d clip %d prevent %d\n", g_zenv.ppu->cgram[0], g_zenv.ppu->screenEnabled[0], g_zenv.ppu->screenEnabled[1], g_zenv.ppu->mathEnabled, g_zenv.ppu->halfColor, g_zenv.ppu->subtractColor, g_zenv.ppu->addSubscreen, g_zenv.ppu->fixedColorR, g_zenv.ppu->fixedColorG, g_zenv.ppu->fixedColorB, g_zenv.ppu->clipMode, g_zenv.ppu->preventMathMode);
    return 0;
  }
  if (!strcmp(mode, "enter") && (argc == 5 || argc == 6)) {  // <slot> <entrance> <prefix> <new slot, 0: none> [<room>]: goes inside, writes the 2D picture and the maps of the room
    SaveLoadSlot(kSaveLoad_Load, atoi(argv[1]));
    ZeldaRunFrame(0);
    if (argc == 6) g_warp = strtol(argv[5], NULL, 16);
    GoInside(atoi(argv[2]));
    char name[1024];
    snprintf(name, sizeof(name), "%s.ppm", argv[3]);
    Shot(name);
    const Ppu *p = g_zenv.ppu;
    printf("entrance %d room %x module %d.%d link %d,%d scroll %d,%d screens %x/%x math %x half %d addsub %d bg2prop %x collision %x tilemaps %x %x wide %d high %d tiles %x\n", atoi(argv[2]), dungeon_room_index, main_module_index, submodule_index, link_x_coord, link_y_coord, BG2HOFS_copy2, BG2VOFS_copy2,
           p->screenEnabled[0], p->screenEnabled[1], p->mathEnabled, p->halfColor, p->addSubscreen, dung_hdr_bg2_properties, dung_hdr_collision, p->bgLayer[0].tilemapAdr, p->bgLayer[1].tilemapAdr, p->bgLayer[1].tilemapWider, p->bgLayer[1].tilemapHigher, p->bgLayer[1].tileAdr);
    snprintf(name, sizeof(name), "%s.room", argv[3]);
    FILE *f = fopen(name, "wb");
    if (f) fwrite(dung_bg2, 2, 4096, f), fwrite(dung_bg1, 2, 4096, f), fwrite(dung_bg2_attr_table, 1, 4096, f), fwrite(dung_bg1_attr_table, 1, 4096, f), fwrite(p->vram, 2, 0x8000, f), fwrite(p->cgram, 2, 256, f), fclose(f);
    if (atoi(argv[4])) SaveLoadSlot(kSaveLoad_Save, atoi(argv[4]));
    return 0;
  }
  if (!strcmp(mode, "entrances") && argc == 1) {  // where the doors of the overworld are
    for (int i = 0; i < kOverworld_Entrance_Area_SIZE / 2; i++) {
      const int a = kOverworld_Entrance_Area[i], p = kOverworld_Entrance_Pos[i] / 2;
      printf("entrance %d area %x at %d %d leads to %d\n", i, a, (a & 7) * 512 + (p & 63) * 16, (a >> 3 & 7) * 512 + (p >> 6) * 16, kOverworld_Entrance_Id[i]);
    }
    return 0;
  }
  if (!strcmp(mode, "lintels") && argc == 4) {  // <slot> <first room> <last>: the openings of all rooms that cover Link
    void Hd2dDev_Lintels(const Hd2dScene *s, int place);
    for (int r = strtol(argv[2], NULL, 16); r <= strtol(argv[3], NULL, 16); r++) {
      SaveLoadSlot(kSaveLoad_Load, atoi(argv[1]));
      ZeldaRunFrame(0);
      kEntranceData_rooms[4] = r;
      GoInside(4);
      if (dungeon_room_index == r) Hd2dDev_Lintels(Hd2dScene_Capture(), r);
    }
    return 0;
  }
  if (!strcmp(mode, "openings") && argc == 4) {  // <slot> <first area> <last>: the same outside
    void Hd2dDev_Lintels(const Hd2dScene *s, int place);
    for (int r = strtol(argv[2], NULL, 16); r <= strtol(argv[3], NULL, 16); r++) {
      SaveLoadSlot(kSaveLoad_Load, atoi(argv[1]));
      ZeldaRunFrame(0);
      GoToArea(r);
      for (int k = 0; k < 4; k++) ZeldaRunFrame(0);
      Hd2dDev_Lintels(Hd2dScene_Capture(), r);
    }
    return 0;
  }
  if (!strcmp(mode, "rungs") && argc == 5) {  // <slot> <0 outside, 1 inside> <first area or room> <last>: how much of Link is hidden on each step
    g_spots = true, g_spot_slot = atoi(argv[1]), g_spot_inside = atoi(argv[2]), g_spot_place = strtol(argv[3], NULL, 16), g_spot_last = strtol(argv[4], NULL, 16);
    g_hd2d_dev_hidden = 0;
    return Render(atoi(argv[1]), 0, 1 << 20, 0, 0, 320, 180, "/dev/null");
  }
  if (!strcmp(mode, "under") && argc == 2) {  // <slot>: the rooms in which one can walk below the floor of the upper level, and where
    for (int r = 0; r < 296; r++) {
      SaveLoadSlot(kSaveLoad_Load, atoi(argv[1]));
      ZeldaRunFrame(0);
      const int e = 4;
      kEntranceData_rooms[e] = r;
      GoInside(e);
      static uint8 seen[4096];
      static int queue[4096];
      int n = 0, low = 0, found = 0, x0 = 64, y0 = 64, x1 = 0, y1 = 0;
      memset(seen, 0, sizeof(seen));
      for (int i = 0; i < 4096; i++) if (dung_bg2_attr_table[i] == 0x1c && (dung_bg1_attr_table[i] == 0 || dung_bg1_attr_table[i] == 9)) seen[i] = 1, queue[n++] = i, low++;
      for (int q = 0; q < n; q++) {
        const int i = queue[q], x = i & 63, y = i >> 6;
        if (dung_bg2_attr_table[i] != 0x1c) found++, x0 = IntMin(x0, x), y0 = IntMin(y0, y), x1 = IntMax(x1, x), y1 = IntMax(y1, y);
        for (int k = 0; k < 4; k++) {
          const int cx = x + (k == 0) - (k == 1), cy = y + (k == 2) - (k == 3), j = cy * 64 + cx;
          if (cx < 0 || cy < 0 || cx > 63 || cy > 63 || seen[j] || (dung_bg1_attr_table[j] != 0 && dung_bg1_attr_table[j] != 9)) continue;
          seen[j] = 1, queue[n++] = j;
        }
      }
      if (dungeon_room_index == r && getenv("FLIGHTS")) for (int i = 65; i < 4096; i++) {  // stairs into other rooms
        const uint8 *t = dung_bg2_attr_table[i] == 0x1c ? dung_bg1_attr_table : dung_bg2_attr_table;
        if (t[i] >= 0x30 && t[i] <= 0x37 && t[i - 1] != t[i] && t[i - 64] != t[i]) printf("flight %x %d %d attr %x above %x below %x low %d\n", r, i & 63, i >> 6, t[i], t[i - 64], t[i + 128], t == dung_bg1_attr_table);
      }
      if (dungeon_room_index == r && found) printf("room %x: low %d under %d in %d,%d - %d,%d\n", r, low, found, x0, y0, x1, y1);
      if (dungeon_room_index == r && found && getenv("CELLS")) for (int y = 0; y < 64; y++, printf("\n")) for (int x = 0; x < 64; x++) { const int i = y * 64 + x; putchar(seen[i] ? dung_bg2_attr_table[i] == 0x1c ? 'l' : dung_bg2_attr_table[i] == 0 ? 'B' : 'w' : dung_bg2_attr_table[i] == 0 ? '.' : dung_bg2_attr_table[i] >= 0x1d && dung_bg2_attr_table[i] <= 0x3f ? 's' : ' '); }
    }
    return 0;
  }
  if (!strcmp(mode, "tiles") && argc == 4) {  // <slot> <entrance> <prefix>: the tiles of a dungeon and the room made of them
    static uint32 sheet[256 * 256], room[512 * 512];
    static int uses[1024][8];
    SaveLoadSlot(kSaveLoad_Load, atoi(argv[1]));
    ZeldaRunFrame(0);
    GoInside(atoi(argv[2]));
    const Ppu *ppu = g_zenv.ppu;
    const uint16 *layers[2] = { dung_bg2, dung_bg1 };
    for (int l = 0; l < 2; l++)
      for (int i = 0; i < 4096; i++) uses[layers[l][i] & 0x3ff][layers[l][i] >> 10 & 7]++;
#define PIXEL(t, x, y) ({ const uint16 *v = &ppu->vram[(ppu->bgLayer[1].tileAdr + (t) * 16 + (y)) & 0x7fff]; int b = 7 - (x); \
    (v[0] >> b & 1) | (v[0] >> (b + 8) & 1) << 1 | (v[8] >> b & 1) << 2 | (v[8] >> (b + 8) & 1) << 3; })
#define COLOUR(c) ({ int k = (c); (uint32)((k & 31) * 255 / 31 << 16 | (k >> 5 & 31) * 255 / 31 << 8 | (k >> 10 & 31) * 255 / 31); })
    int used = 0, common = 2, sum[8] = { 0 };
    for (int t = 0; t < 1024; t++) for (int k = 0; k < 8; k++) sum[k] += uses[t][k];
    for (int k = 3; k < 8; k++) if (sum[k] > sum[common]) common = k;  // 0 and 1 are the hearts and texts
    for (int t = 0; t < 1024; t++) {
      int best = 0;
      for (int k = 1; k < 8; k++) if (uses[t][k] > uses[t][best]) best = k;
      used += uses[t][best] != 0;
      for (int i = 0; i < 64; i++) {
        const int c = PIXEL(t, i & 7, i >> 3);
        sheet[((t >> 5) * 8 + (i >> 3)) * 256 + (t & 31) * 8 + (i & 7)] = !c ? 0 : uses[t][best] ? COLOUR(ppu->cgram[best * 16 + c]) : COLOUR(ppu->cgram[common * 16 + c]) >> 1 & 0x7f7f7f;  // unused ones darker
      }
    }
    for (int l = 0; l < 2; l++)
      for (int i = 0; i < 512 * 512; i++) {
        const int x = i & 511, y = i >> 9, w = layers[l][(y >> 3) * 64 + (x >> 3)];
        const int c = PIXEL(w & 0x3ff, w & 0x4000 ? 7 - (x & 7) : x & 7, w & 0x8000 ? 7 - (y & 7) : y & 7);
        if (c) room[i] = COLOUR(ppu->cgram[(w >> 10 & 7) * 16 + c]);
      }
    char name[512];
    snprintf(name, sizeof(name), "%s_tiles.ppm", argv[3]), Hd2dDev_WritePpm(name, sheet, 256, 256);
    snprintf(name, sizeof(name), "%s_room.ppm", argv[3]), Hd2dDev_WritePpm(name, room, 512, 512);
    printf("room %x, tiles used %d\n", dungeon_room_index, used);
    return 0;
  }
  // <slot> <room> <entrance of that dungeon, or the one to use as it is> <x> <y in the room, -1: as it is> <new slot>: right in front of a boss
  if (!strcmp(mode, "boss") && argc == 7) {
    const int room = strtol(argv[2], NULL, 16), e = atoi(argv[3]), x = atoi(argv[4]), y = atoi(argv[5]);
    SaveLoadSlot(kSaveLoad_Load, atoi(argv[1]));
    ZeldaRunFrame(0);
    const int rx = (room & 15) * 512, ry = (room >> 4) * 512, wide = x > 200 && x < 312, right = x >= 256 && !wide, low = y >= 256;
    if (x >= 0) {
      kEntranceData_rooms[e] = room;
      kEntranceData_playerX[e] = rx + x, kEntranceData_playerY[e] = ry + y;
      kEntranceData_scrollX[e] = rx + right * 256, kEntranceData_scrollY[e] = ry + 16 + low * 256;
      kEntranceData_cameraX[e] = 127 + right * 256, kEntranceData_cameraY[e] = 135 + low * 256;
      uint8 *c = kEntranceData_relativeCoords + e * 8;
      c[0] = (ry >> 8) + low, c[1] = ry >> 8, c[2] = (ry >> 8) + low, c[3] = (ry >> 8) + 1;
      c[4] = (rx >> 8) + right, c[5] = rx >> 8, c[6] = (rx >> 8) + right, c[7] = (rx >> 8) + 1;
      if (wide) {  // more than one screen, the camera follows Link
        kEntranceData_scrollX[e] = rx + x - 120, kEntranceData_cameraX[e] = x + 7;
        kEntranceData_scrollY[e] = ry + IntMin(y - 112, 272), kEntranceData_cameraY[e] = IntMin(y - 112, 272) + 119;
      }
      kEntranceData_quadrant1[e] = wide ? 0x22 : 0, kEntranceData_quadrant2[e] = right << 4 | low << 1;
      kEntranceData_startingBg[e] = 0, kEntranceData_doorSettings[e] = 0, kEntranceData_doorwayOrientation[e] = 0;
    }
    kEntranceData_musicTrack[e] = room ? 0x15 : 0x1f;
    save_dung_info[room] = 0;
    if (room == 0xac) save_dung_info[0x65] |= 0x100, save_dung_info[room] = 0x200, follower_indicator = 0;  // light falls in, the maiden has shown herself
    savegame_is_darkworld = room == 0xc8 || room == 0x33 || room == 7 || room == 0x20 ? 0 : 0x40;
    if (kEntranceData_palace[e] > 0) {  // the prize is still to be won, else the doors open at once and nothing falls
      static const uint8 kPrize[14] = { 0, 0, 4, 2, 0, 0x10, 2, 1, 0x40, 4, 1, 0x20, 8, 0 };
      uint8 *won = room != 0xc8 && room != 0x33 && room != 7 ? &link_has_crystals : &link_which_pendants;
      *won &= ~kPrize[kEntranceData_palace[e] >> 1];
    }
    link_item_bow = 4, link_num_arrows = 70, link_item_bombs = 50, link_sword_type = 4, link_shield_type = 3, link_armor = 2;
    link_health_capacity = link_health_current = 160, link_magic_power = 128;
    GoInside(e);
    const int cell = ((link_y_coord + 20) >> 3 & 63) * 64 + ((link_x_coord + 8) >> 3 & 63);
    printf("room %x module %d.%d link %d,%d floor %x low %d sprites", dungeon_room_index, main_module_index, submodule_index, link_x_coord - rx, link_y_coord - ry, (link_is_on_lower_level ? dung_bg1_attr_table : dung_bg2_attr_table)[cell], link_is_on_lower_level);
    for (int k = 0; k < 16; k++) if (sprite_state[k]) printf(" %02x@%d,%d", sprite_type[k], Sprite_GetX(k) - rx, Sprite_GetY(k) - ry);
    printf("\n");
    link_health_current = 160;
    PatchCommand('k');
    SaveLoadSlot(kSaveLoad_Save, atoi(argv[6]));
    return 0;
  }
  if (!strcmp(mode, "toggle") && argc == 2) {  // press H through the key map, twice
    g_toggle_test = true;
    return Render(atoi(argv[1]), 0, 180, 0, 0, 640, 360, "/dev/null");
  }
  if (getenv("FIGURE")) {  // which one of those in the directory figuren
    const int id = LinkFigures_Id(atoi(getenv("FIGURE")));
    g_hd2d_prefs.figure = g_hd2d_prefs.figure_of[0] = g_hd2d_prefs.figure_of[1] = g_hd2d_prefs.figure_of[2] = id, LinkFigures_Use(LinkFigures_Find(id));
  }
  if (getenv("CLOCK")) g_hd2d_prefs.clock = atoi(getenv("CLOCK"));
  if (getenv("SAND")) g_hd2d_prefs.sand = atoi(getenv("SAND"));
  if (getenv("LAWN")) g_hd2d_prefs.lawn = atoi(getenv("LAWN"));
  if (getenv("TRACKS")) g_hd2d_prefs.tracks = atoi(getenv("TRACKS"));
  if (getenv("SEELINK")) g_hd2d_prefs.see_link = atoi(getenv("SEELINK"));
  if (!strcmp(mode, "shot") && argc == 7 && getenv("FILTERS")) Hd2d_ToggleFilters();
  if (getenv("NOEFFECTS")) Hd2d_ToggleEffects();
  if (getenv("EFFECTS_OFF")) g_hd2d_prefs.effects_off = strtol(getenv("EFFECTS_OFF"), NULL, 16);  // a bit for each part, see hd2d.h
  // The filters of the emulators: REFINE 1 to 8, TV 1 to 4, SCAN 1 to 3, GREY 1, TUBE 1 to 3, OLD: 4:3, FINE: weaker. FLAT: the original view
  if (getenv("REFINE")) g_hd2d_prefs.refine = atoi(getenv("REFINE"));
  if (getenv("TV")) g_hd2d_prefs.tv = atoi(getenv("TV"));
  if (getenv("SCAN")) g_hd2d_prefs.scan = atoi(getenv("SCAN"));
  if (getenv("TUBE")) g_hd2d_prefs.tube = atoi(getenv("TUBE"));
  if (getenv("PITCH")) g_hd2d_prefs.angle = atoi(getenv("PITCH")) - kHd2dAngle_Usual;
  if (getenv("SHARP")) g_hd2d_prefs.sharp = atoi(getenv("SHARP"));
  if (getenv("FINE")) g_hd2d_prefs.tube_fine = 1;
  if (getenv("OLD")) g_hd2d_prefs.tube_old = 1;
  if (getenv("GREY")) g_hd2d_prefs.grey = atoi(getenv("GREY"));
  if (getenv("SEAMLESS")) g_hd2d_prefs.seamless = atoi(getenv("SEAMLESS"));  // 0: the overworld has borders
  if (getenv("FLAT")) Hd2d_SetEnabled(false, true);
  if (!strcmp(mode, "pairs") && (argc == 7 || argc == 9)) {  // <slot> <frames> <buttons> <buttons later> <item> <dir> [<x> <y>]: every frame in 3D and in 2D
    if (argc == 9) g_look_x = atoi(argv[7]), g_look_y = atoi(argv[8]);
    if (getenv("AREA")) g_look_area = strtol(getenv("AREA"), NULL, 16);
    if (getenv("FILTERS")) Hd2d_ToggleFilters();
    g_pairs = true, g_then = strtol(argv[4], NULL, 16), g_item = atoi(argv[5]);
    return Render(atoi(argv[1]), getenv("FIRST") ? atoi(getenv("FIRST")) : 0, atoi(argv[2]), getenv("EVERY") ? atoi(getenv("EVERY")) : 1, strtol(argv[3], NULL, 16), 960, 540, argv[6]);
  }
  if (!strcmp(mode, "shot") && argc == 7)
    return Render(atoi(argv[1]), 0, atoi(argv[2]), 0, strtol(argv[3], NULL, 16), atoi(argv[4]), atoi(argv[5]), argv[6]);
  if (!strcmp(mode, "look") && argc == 7) {
    g_look_x = atoi(argv[2]), g_look_y = atoi(argv[3]);
    return Render(atoi(argv[1]), 0, 2, 0, 0, atoi(argv[4]), atoi(argv[5]), argv[6]);
  }
  if (!strcmp(mode, "room") && (argc == 6 || argc == 8)) {  // <slot> <entrance> <w> <h> <out> [x y]: behind an entrance
    g_enter = atoi(argv[2]);
    if (getenv("FILTERS")) Hd2d_ToggleFilters();
    if (getenv("WARP")) g_warp = strtol(getenv("WARP"), NULL, 16);  // on to another room; FLOOD=1: the dams are open
    if (argc == 8) g_look_x = atoi(argv[6]), g_look_y = atoi(argv[7]);
    return Render(atoi(argv[1]), 0, getenv("FRAMES") ? atoi(getenv("FRAMES")) : 3, 0, 0, atoi(argv[3]), atoi(argv[4]), argv[5]);
  }
  if (!strcmp(mode, "whole") && argc == 7) {  // <slot> <entrance> <room> <w> <h> <out>: all of a room, reached by a warp
    if (getenv("FILTERS")) Hd2d_ToggleFilters();
    g_enter = atoi(argv[2]), g_warp = strtol(argv[3], NULL, 16), g_hd2d_dev_zoom = 2.2f;
    return Render(atoi(argv[1]), 0, getenv("FRAMES") ? atoi(getenv("FRAMES")) : 3, 0, 0, atoi(argv[4]), atoi(argv[5]), argv[6]);
  }
  if (!strcmp(mode, "walk") && argc == 11) {  // <slot> <entrance> <w> <h> <out> <x> <y> <buttons> <frames> <every>: the same, then walk
    g_enter = atoi(argv[2]), g_look_x = atoi(argv[6]), g_look_y = atoi(argv[7]);
    if (getenv("WARP")) g_warp = strtol(getenv("WARP"), NULL, 16);
    g_pairs = true;
    if (getenv("FILTERS")) Hd2d_ToggleFilters();
    return Render(atoi(argv[1]), 0, atoi(argv[9]), atoi(argv[10]), strtol(argv[8], NULL, 16), atoi(argv[3]), atoi(argv[4]), argv[5]);
  }
  if (!strcmp(mode, "view") && argc == 8) {
    if (getenv("FILTERS")) Hd2d_ToggleFilters();
    g_look_area = strtol(argv[2], NULL, 16), g_look_x = atoi(argv[3]), g_look_y = atoi(argv[4]);
    return Render(atoi(argv[1]), 0, getenv("FRAMES") ? atoi(getenv("FRAMES")) : 3, 0, 0, atoi(argv[5]), atoi(argv[6]), argv[7]);
  }
  if (!strcmp(mode, "world") && argc == 3) {  // pictures of all areas in their own colours
    bool done[128] = { 0 };
    for (int scr = 0; scr < 128; scr++) {
      if (done[scr]) continue;
      bool big = !kOverworldMapIsSmall[scr & 63];
      for (int k = 0; k < (big ? 4 : 1); k++) done[(scr + (k >> 1) * 8 + (k & 1)) & 127] = true;
      SaveLoadSlot(kSaveLoad_Load, atoi(argv[1]));
      GoToArea(scr);
      ZeldaRunFrame(0);
      Shot("/dev/null");
      char a[1024];
      snprintf(a, sizeof(a), "%s/%02x.ppm", argv[2], scr);
      DumpMap(a, "/dev/null");
      snprintf(a, sizeof(a), "%s/%02x.ground", argv[2], scr);
      Hd2d_DumpGround(Hd2dScene_Capture(), a);
    }
    return 0;
  }
  if (!strcmp(mode, "tour") && argc == 6)
    return Render(256 + atoi(argv[1]), atoi(argv[2]), atoi(argv[3]), atoi(argv[4]), 0, 640, 360, argv[5]);
  fprintf(stderr, "usage: see hd2d/dev.c\n");
  return 2;
}
