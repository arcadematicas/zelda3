#include "hd2d/stage.h"
#include "src/zelda_rtl.h"
#include "src/variables.h"
#include "snes/ppu.h"

static uint32_t Colour(uint16_t c) {
  const uint32_t r = c & 31, g = c >> 5 & 31, b = c >> 10 & 31;
  return (r << 3 | r >> 2) | (g << 3 | g >> 2) << 8 | (b << 3 | b >> 2) << 16 | 0xff000000u;
}

// high: where the layer lies in front, may be NULL
static void TakeLayer(const Ppu *p, int n, uint32_t *out, uint8_t *high) {
  const BgLayer *l = &p->bgLayer[n];
  const bool two = n == 2;  // bits for each pixel, half of the others
  // Where a name is chosen the letters scroll from the middle of the picture on, and only inside their frame.
  const bool letters = two && irq_flag && main_module_index == 4;
  for (int y = 0; y < 224; y++)
    for (int x = 0; x < 256; x++) {
      const bool low = y >= 127;
      if (letters && low && (x < 24 || x >= 232)) { out[y * 256 + x] = 0; continue; }
      const int mx = x + (letters ? low ? selectfile_var8 : BG3HOFS_copy2 : l->hScroll), my = y + 1 + (letters ? low ? 0 : BG3VOFS_copy2 : l->vScroll);
      int map = l->tilemapAdr + ((my >> 3 & 31) << 5) + (mx >> 3 & 31);
      if ((mx & 0x100) && l->tilemapWider) map += 0x400;
      if ((my & 0x100) && l->tilemapHigher) map += l->tilemapWider ? 0x800 : 0x400;
      const uint16_t t = p->vram[map & 0x7fff];
      const int row = t & 0x8000 ? 7 - (my & 7) : my & 7, k = t & 0x4000 ? mx & 7 : 7 - (mx & 7);
      const int at = l->tileAdr + (t & 0x3ff) * (two ? 8 : 16) + row;
      const uint16_t a = p->vram[at & 0x7fff], b = two ? 0 : p->vram[(at + 8) & 0x7fff];
      const int c = (a >> k & 1) | (a >> (k + 8) & 1) << 1 | (b >> k & 1) << 2 | (b >> (k + 8) & 1) << 3;
      out[y * 256 + x] = c ? Colour(p->cgram[(t >> 10 & 7) * (two ? 4 : 16) + c]) : 0;
      if (high) high[y * 256 + x] = t >> 13 & 1;
    }
}

static uint8_t g_rank[256 * 224];  // of the figure at this spot, 1 to 4

static void TakeFigures(const Ppu *p, uint32_t *out, uint8_t *level) {
  static const uint8 kSizes[8][2] = { { 8, 16 }, { 8, 32 }, { 8, 64 }, { 16, 32 }, { 16, 64 }, { 32, 64 }, { 16, 32 }, { 16, 32 } };
  memset(out, 0, 256 * 224 * 4), memset(g_rank, 0, sizeof(g_rank));
  for (int i = 127; i >= 0; i--) {
    const int high = p->oam[0x100 + (i >> 3)] >> ((i & 7) * 2) & 3, size = kSizes[p->objSize & 7][high >> 1];
    int x = (p->oam[i * 2] & 0xff) | (high & 1) << 8, y = p->oam[i * 2] >> 8;
    const uint16_t t = p->oam[i * 2 + 1];
    if ((t >> 9 & 7) == 5 && (t & 0x1ff) >= 0x180 && (t & 0x1ff) < 0x1b0) continue;  // a piece of the Triforce, it is drawn as a body
    if (x >= 256) x -= 512;
    if (y >= 224) y -= 256;
    for (int py = 0; py < size; py++)
      for (int px = 0; px < size; px++) {
        const int sx = x + px, sy = y + py;
        if (sx < 0 || sx >= 256 || sy < 0 || sy >= 224) continue;
        const int u = t & 0x4000 ? size - 1 - px : px, v = t & 0x8000 ? size - 1 - py : py;
        const int tile = (((t >> 4 & 15) + (v >> 3)) & 15) << 4 | ((t & 15) + (u >> 3) & 15);
        const int at = (t & 0x100 ? p->objTileAdr2 : p->objTileAdr1) + tile * 16 + (v & 7), k = 7 - (u & 7);
        const uint16_t a = p->vram[at & 0x7fff], b = p->vram[(at + 8) & 0x7fff];
        const int c = (a >> k & 1) | (a >> (k + 8) & 1) << 1 | (b >> k & 1) << 2 | (b >> (k + 8) & 1) << 3;
        if (!c) continue;
        out[sy * 256 + sx] = Colour(p->cgram[128 + (t >> 9 & 7) * 16 + c]), g_rank[sy * 256 + sx] = 1 + (t >> 12 & 3);
        if (level) level[sy * 256 + sx] = t >> 12 & 3;
      }
  }
}


// The drawing marks tiles of the first layer that lie over all figures but those of the highest rank.
static void TakeFront(const Ppu *p, const uint32_t *px, uint32_t *front) {
  const BgLayer *l = &p->bgLayer[0];
  for (int y = 0; y < 224; y++)
    for (int x = 0; x < 256; x++) {
      const int mx = x + l->hScroll, my = y + 1 + l->vScroll, i = y * 256 + x;
      int map = l->tilemapAdr + ((my >> 3 & 31) << 5) + (mx >> 3 & 31);
      if ((mx & 0x100) && l->tilemapWider) map += 0x400;
      if ((my & 0x100) && l->tilemapHigher) map += l->tilemapWider ? 0x800 : 0x400;
      front[i] = (p->vram[map & 0x7fff] & 0x2000) && g_rank[i] < 4 ? px[i] : 0;
    }
}

static struct { uint8_t on, big, flags, ch; uint16_t x, y; } g_markers[17];  // 16: Link in the map of the flute

void Hd2dStage_Marker(int slot, uint8_t big, uint8_t flags, uint8_t ch) {
  const int k = slot == 16 ? 16 : slot & 15;
  g_markers[k].on = 1, g_markers[k].big = big & 2, g_markers[k].flags = flags, g_markers[k].ch = ch;
  g_markers[k].x = link_x_coord_spexit, g_markers[k].y = link_y_coord_spexit;
}

static void TakeMarkers(const Ppu *p, Hd2dStage *s) {
  s->num_markers = 0;
  for (int k = 0; k < 17; k++) {
    if (!g_markers[k].on) continue;
    g_markers[k].on = 0;  // the game names them again in every frame
    Hd2dMarker *m = &s->markers[s->num_markers++];
    m->x = 128 + g_markers[k].x / 16.0f, m->y = 128 + g_markers[k].y / 16.0f, m->size = g_markers[k].big ? 16 : 8;
    for (int y = 0; y < 16; y++)
      for (int x = 0; x < 16; x++) {
        const int f = g_markers[k].flags, u = f & 0x40 ? m->size - 1 - x : x, v = f & 0x80 ? m->size - 1 - y : y;
        if (x >= m->size || y >= m->size) { m->px[y * 16 + x] = 0; continue; }
        const int at = (f & 1 ? p->objTileAdr2 : p->objTileAdr1) + (g_markers[k].ch + (v >> 3) * 16 + (u >> 3)) * 16 + (v & 7), bit = 7 - (u & 7);
        const uint16_t a = p->vram[at & 0x7fff], b = p->vram[(at + 8) & 0x7fff];
        const int c = (a >> bit & 1) | (a >> (bit + 8) & 1) << 1 | (b >> bit & 1) << 2 | (b >> (bit + 8) & 1) << 3;
        m->px[y * 16 + x] = c ? Colour(p->cgram[128 + (f >> 1 & 7) * 16 + c]) : 0;
      }
  }
}

// The choice of a saved game lies on a wall of green stones. In its place the land shall be seen, and what
// the wooden frames enclose becomes a dark pane: value 1, colour without cover.
static void OpenWall(const Ppu *p, uint32_t *px) {
  const BgLayer *l = &p->bgLayer[0];
  uint8 stone[1024] = { 0 };
  for (int i = 0; i < 28; i++) for (int k = 0; k < 32; k += 31) stone[p->vram[(l->tilemapAdr + i * 32 + k) & 0x7fff] & 0x3ff] = 1;
  for (int i = 0; i < 32; i++) for (int k = 0; k < 28; k += 27) stone[p->vram[(l->tilemapAdr + k * 32 + i) & 0x7fff] & 0x3ff] = 1;
  for (int y = 0; y < 224; y++)
    for (int x = 0; x < 256; x++) {
      const uint16_t t = p->vram[(l->tilemapAdr + ((y + 1 + l->vScroll) >> 3 & 31) * 32 + ((x + l->hScroll) >> 3 & 31)) & 0x7fff];
      if (stone[t & 0x3ff]) px[y * 256 + x] = 0;
      else if (!(px[y * 256 + x] >> 24)) px[y * 256 + x] = 1;
    }
}

bool Hd2dStage_Floors(void) { return main_module_index == 14 && submodule_index == 3 && overworld_map_state >= 1 && overworld_map_state <= 6; }

// The map of a dungeon: the layers put together the way the console does it.
static void TakeFloors(const Ppu *p, uint32_t *out) {
  static uint32_t px[kHd2dLayers][256 * 224];
  static uint8_t at[kHd2dLayers][256 * 224];
  const int on = p->screenEnabled[0] | p->screenEnabled[1];
  for (int i = 0; i < 3; i++) if (on >> i & 1) TakeLayer(p, i, px[i], at[i]); else memset(px[i], 0, sizeof(px[i]));
  if (on >> 4 & 1) TakeFigures(p, px[3], at[3]); else memset(px[3], 0, sizeof(px[3]));
  const uint32_t back = Colour(p->cgram[0]);
  for (int i = 0; i < 256 * 224; i++) {
    uint32_t c = back;
    int best = -1;
    for (int k = 0; k < kHd2dLayers; k++) {
      if (!px[k][i]) continue;
      static const uint8_t kFront[3][2] = { { 8, 12 }, { 7, 11 }, { 1, 15 } };
      int front = k == 3 ? 2 + 4 * at[k][i] : kFront[k][at[k][i]];
      if (!(p->screenEnabled[0] >> (k == 3 ? 4 : k) & 1)) front = 0;  // it only shows where nothing else is
      if (front > best) best = front, c = px[k][i];
    }
    out[i] = c;
  }
}

const Hd2dStage *Hd2dStage_Capture(void) {
  static Hd2dStage s;
  const Ppu *p = g_zenv.ppu;
  const int m = main_module_index;
  const bool map = p->mode == 7 && ((m == 14 && (submodule_index == 7 || submodule_index == 10)) || (m == 20 && attract_sequence == 1));
  const bool floors = Hd2dStage_Floors() && p->mode == 1;
  s.kind = p->forcedBlank ? kHd2dStage_None : floors ? kHd2dStage_Floors : map ? kHd2dStage_Map : p->mode != 1 ? kHd2dStage_None :
           m == 0 || (m == 26 && submodule_index >= 34) ? kHd2dStage_Title : m >= 1 && m <= 4 ? kHd2dStage_Menu : m == 25 && subsubmodule_index >= 5 ? kHd2dStage_Triforce : kHd2dStage_None;
  if (!s.kind) { memset(g_markers, 0, sizeof(g_markers)); return &s; }
  s.brightness = p->brightness / 15.0f;
  s.cgram = p->cgram, s.num_gold = s.num_markers = 0;
  if (map) {
    s.map_vram = p->vram, s.seasons = m == 14 && !(BYTE(overworld_screen_index) & 0x40) && sram_progress_indicator >= 2;
    if (m == 20) s.map_x = 256, s.map_y = 250, s.map_near = 1 - timer_for_mode7_zoom / 255.0f;
    else if (!overworld_map_flags) s.map_x = 256, s.map_y = 256, s.map_near = 0;
    else s.map_near = 0.62f, s.map_x = 256 + ((int16)(BG1HOFS_copy2 - 0x80)) / 2.5f, s.map_y = 200 + (int16)BG1VOFS_copy2;
    TakeMarkers(p, &s);
    return &s;
  }
  if (floors) {
    s.shown[0] = true, s.shown[1] = s.shown[2] = s.shown[3] = s.land = s.names = false;
    TakeFloors(p, s.px[0]);
    return &s;
  }
  for (int i = 0; i < 3; i++)
    if ((s.shown[i] = (p->screenEnabled[0] | p->screenEnabled[1]) >> i & 1)) TakeLayer(p, i, s.px[i], NULL);
  if ((s.shown[3] = p->screenEnabled[0] >> 4 & 1)) TakeFigures(p, s.px[3], NULL);
  if ((s.over = s.kind == kHd2dStage_Title && s.shown[0] && s.shown[3])) TakeFront(p, s.px[0], s.front);
  if (s.kind == kHd2dStage_Menu && s.shown[0]) OpenWall(p, s.px[0]);
  if (m == 26) s.shown[1] = false;  // the land takes the place of the drawn sky
  s.names = m == 26;
  s.land = s.names || s.kind == kHd2dStage_Menu || (s.kind == kHd2dStage_Title && submodule_index >= 7 && submodule_index <= 8);
  if (s.kind != kHd2dStage_Menu && s.shown[3])
    for (int k = 0; k < 3; k++) {
      if (!intro_sprite_isinited[k] || (intro_sprite_subtype[k] != 0 && intro_sprite_subtype[k] < 4)) continue;
      Hd2dGold *g = &s.gold[s.num_gold++];
      g->x = (int16)(intro_x_hi[k] << 8 | intro_x_lo[k]) + 32, g->y = (int16)(intro_y_hi[k] << 8 | intro_y_lo[k]) + 32;
      // The game sets the pieces down in whole dots of its coarse picture: the upper one a dot too far to the left,
      // and all of them a little into each other. Solid bodies have to meet exactly at their corners.
      static const float kMeet[2][3][2] = { { { -0.33f, 1.33f }, { 1, -1.33f }, { 0.33f, 1.33f } }, { { 0.19f, 0.81f }, { 1, -0.81f }, { -0.19f, 0.81f } } };
      if (intro_sprite_subtype[k] < 7) {
        const float *meet = kMeet[intro_sprite_subtype[k] >= 4][k];
        g->x += meet[0], g->y += meet[1];
      }
      g->turn = poly_b * 6.2831853f / 256, g->tilt = poly_a * 6.2831853f / 256, g->far = poly_config1 / 255.0f, g->mirrored = k == 2;
    }
  return &s;
}
