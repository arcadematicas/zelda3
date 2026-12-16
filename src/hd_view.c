// 3:2 as on the GBA and 16:10 for the Steam Deck. The game draws its frame as
// always (3:2: 336 x 224, or 360 x 240 with extend_y); of it the window shows a
// part, enlarged (Config.view_w, view_h): in 3:2 the 240 x 160 pixels the GBA
// shows, in 16:10 320 x 200, a quarter of the 1280 x 800 of the Steam Deck.
// Texts and menus are laid out for the whole frame: they are drawn apart, at
// their usual size, over the enlarged part; the HUD is laid out on the width of
// the part and drawn in it, so that its pixels are as large as the game's.
//
// Where the GBA version keeps its view (from its code, and measured while
// walking): outdoors Link is 111 pixels from the left and about 68 from the
// top (61-71, it depends on the last exit or edge); in a room the view is 8
// pixels right of the SNES camera and Link 77 pixels from the top. Always
// inside the 256 x 224 of the SNES camera, so that it stops at the edges of
// areas and rooms as the GBA does. The 320 x 200 view has the same middle; wider
// than the SNES camera, it has its middle column, as the wide screens.
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "hd_view.h"
#include "zelda_rtl.h"
#include "variables.h"
#include "config.h"
#include "util.h"
#include "hd_fx.h"
#include "hd_hud.h"
#include "hd_trans.h"
#include "hd_world.h"

enum {
  // Link's point from the middle of the view: -9 and -12 outdoors, -3 in a
  // room (on the GBA 111, 68 and 77 from the corner)
  kOutLinkX = -9, kOutLinkY = -12, kRoomLinkY = -3,
  kNoHud = -0x7fff,  // no row of the HUD on this line
  kOpenFrames = 24,  // GAME OVER: frames to go to the whole frame
};

// Layer byte of a pixel of BG3 in the picture without the interface
#define kUiPixel 0xff000000u

extern int g_render_bias_x, g_render_bias_y;
extern int g_view_shift_x, g_view_shift_y;

static struct {
  bool on;
  bool has;               // prev and cur are of the scene shown
  int prev[2], cur[2];    // top left of the view, world pixels
  uint8 frame;            // game frame of cur (HdFx_GameSteps)
  int open;               // 0 = the part, kOpenFrames = the whole frame
  int x, y, w, h;         // shown part of the frame
  int fw, fh, bri;
  size_t cap;
  uint32 *bg3, *scene, *base, *pic, *ui, *crop;
} g_v;

bool HdView_Active(void) {
  return g_v.on;
}

static bool Wanted(Ppu *ppu) {
  if (!g_config.view_w || ppu->extraLeftRight == 0 || ppu->mode == 7 || HdFx_EndingScene() ||
      !(ppu->renderFlags & kPpuRenderFlags_NewRenderer))
    return false;
  int mod = HdFx_SceneModule();
  // death: Link alone on the red and black screen too
  return mod == 7 || mod == 9 || mod == 11 || main_module_index == 18;
}

static bool Grow(int n) {
  if (g_v.cap >= (size_t)n)
    return true;
  uint32 **bufs[] = { &g_v.bg3, &g_v.scene, &g_v.base, &g_v.pic, &g_v.ui, &g_v.crop };
  g_v.cap = 0;
  for (int i = 0; i < countof(bufs); i++) {
    free(*bufs[i]);
    if (!(*bufs[i] = (uint32 *)malloc(n * sizeof(uint32))))
      return false;
  }
  g_v.cap = n;
  return true;
}

static int Clamp(int v, int lo, int hi) {
  return v < lo ? lo : v > hi ? hi : v;
}

// Where the view is in this game frame, as the GBA has it
static void Target(int *t) {
  int w = g_config.view_w, h = g_config.view_h;
  int z = (allow_scroll_z && link_z_coord != 0xffff) ? link_z_coord : 0;
  int lx = link_x_coord + g_trans_link_dx, ly = (uint16)(link_y_coord - z) + g_trans_link_dy;
  if (HdWorld_Active()) {
    // continuous world: its own view is around Link, with land on every side
    t[0] = lx - kOutLinkX - w / 2, t[1] = ly - kOutLinkY - h / 2;
    return;
  }
  // the SNES camera as shown: the fast transitions move it their way
  int cx = BG2HOFS_copy2 + g_view_shift_x, cy = BG2VOFS_copy2 + g_view_shift_y;
  int mod = HdFx_SceneModule();
  bool room = mod == 7 || (mod != 9 && mod != 11 && player_is_indoors);
  t[0] = room || w > 256 ? cx + (256 - w) / 2 : Clamp(lx - kOutLinkX - w / 2, cx, cx + 256 - w);
  t[1] = Clamp(ly - (room ? kRoomLinkY : kOutLinkY) - h / 2, cy, cy + 224 - h);
}

void HdView_BeforeRender(Ppu *ppu, int width, int height) {
  ppu->bg3Out = NULL;
  bool was = g_v.on;
  g_v.on = Wanted(ppu) && Grow(width * height);
  if (!g_v.on) {
    g_v.has = false, g_v.open = 0;
    return;
  }
  g_v.fw = width, g_v.fh = height;
  memset(g_v.bg3, 0, width * height * sizeof(uint32));
  ppu->bg3Out = (uint8 *)g_v.bg3;
  ppu->bg3OutOwner = ppu;
  for (int i = 0; i < countof(ppu->bg3OutHudTop); i++)
    ppu->bg3OutHudTop[i] = kNoHud;

  if (!was)
    g_v.frame = frame_counter;
  int steps = HdFx_GameSteps(&g_v.frame);
  if (!g_v.has || steps) {
    int t[2];
    Target(t);
    for (int i = 0; i < 2; i++) {
      g_v.prev[i] = g_v.has ? g_v.cur[i] : t[i];
      g_v.cur[i] = t[i];
    }
    g_v.has = true;
    // GAME OVER (7-9): letters and menu are laid out for the whole screen
    bool over = main_module_index == 18 && submodule_index >= 6 && submodule_index <= 9;
    g_v.open = over ? IntMin(g_v.open + steps, kOpenFrames) : 0;
  }

  // The map of a dungeon moves the camera, but under the modern one there is
  // the frame kept when it opened (HdInv_MapBackdrop): same part of it
  if (was && main_module_index == 14 && submodule_index == 3)
    return;

  // Between two game frames it moves with the scenery, rounded as it is
  // (ApplyRenderBias), so that Link stays still
  int pos[2], org[2] = { BG2HOFS_copy2 + g_render_bias_x - ppu->extraLeftRight, BG2VOFS_copy2 + g_render_bias_y };
  for (int i = 0; i < 2; i++) {
    int d = g_v.cur[i] - g_v.prev[i];
    pos[i] = g_v.cur[i];
    if (g_interp_alpha < 1.0f && abs(d) <= 24)
      pos[i] -= (int)floorf(d * (1.0f - g_interp_alpha) + 0.5f);
  }
  float o = HdFx_Smooth(0, kOpenFrames, (float)g_v.open);
  int vw = g_config.view_w, vh = g_config.view_h;
  g_v.w = vw + (int)((width - vw) * o + 0.5f);
  g_v.h = vh + (int)((height - vh) * o + 0.5f);
  g_v.x = Clamp((int)(Clamp(pos[0] - org[0], 0, width - vw) * (1 - o) + 0.5f), 0, width - g_v.w);
  g_v.y = Clamp((int)(Clamp(pos[1] - org[1], 0, height - vh) * (1 - o) + 0.5f), 0, height - g_v.h);
}

void HdView_AfterRender(Ppu *ppu, int bri) {
  ppu->bg3Out = NULL;
  g_v.bri = bri;
}

void HdView_ToScene(int *x, int *y) {
  if (!g_v.on)
    return;
  *x = g_v.x + (*x * 2 + 1) * g_v.w / (2 * g_v.fw);
  *y = g_v.y + (*y * 2 + 1) * g_v.h / (2 * g_v.fh);
}

void HdView_Rect(int *x, int *y, int *w, int *h) {
  *x = g_v.x, *y = g_v.y, *w = g_v.w, *h = g_v.h;
}

uint8 *HdView_Scene(int *pitch) {
  *pitch = g_v.fw * 4;
  return (uint8 *)g_v.scene;
}

uint8 *HdView_Base(int *pitch) {
  *pitch = g_v.fw * 4;
  return (uint8 *)g_v.base;
}

// Brightness of the screen and dark outside the circle, which the HUD drawn
// after the PPU has to get too (x, y: point of the frame)
static uint32 HudShade(uint32 c, int x, int y, bool iris) {
  if (iris)
    c = HdFx_ScaleRgb(c, HdFx_IrisCover(x, y, g_v.fw, g_v.fh));
  return HdFx_DimRgb(c, g_v.bri);
}

// The HUD in the part shown of the frame, its pixels as large as the game's
static void DrawHud(Ppu *ppu, bool iris) {
  // rows of the map: the HUD goes down with the START menu, in proportion
  int top = kNoHud;
  for (int y = 0; y < g_v.fh; y++)
    if (ppu->bg3OutHudTop[y] != kNoHud)
      top = top == kNoHud ? ppu->bg3OutHudTop[y] : IntMin(top, ppu->bg3OutHudTop[y]);
  // pieces from this column on stay on the right (GAME OVER, wider view)
  int right = !ppu->hudGba ? 152 : ppu->hudGbaCountersW > 96 ? 160 : 129, w = g_config.view_w;
  if (w > 256)  // magic, and the boxes or the counters, on the left
    right = !ppu->hudGba ? 110 : 150;
  for (int y = 0; top != kNoHud && y < g_v.fh; y++) {
    if (ppu->bg3OutHudTop[y] == kNoHud)
      continue;
    int dy = y - top + top * g_v.h / g_v.fh;
    if ((unsigned)dy >= (unsigned)g_v.h)
      continue;
    const uint32 *src = g_v.bg3 + y * g_v.fw + (g_v.fw - w) / 2;
    uint32 *dst = g_v.scene + (g_v.y + dy) * g_v.fw + g_v.x;
    for (int x = 0; x < w; x++) {
      int dx = x < right ? x : x + g_v.w - w;
      if (src[x] >> 24 == kPpuLayerHud)
        dst[dx] = HudShade(src[x], g_v.x + dx, g_v.y + dy, iris);
    }
  }
  HdHud_Draw((uint8 *)(g_v.scene + g_v.y * g_v.fw + g_v.x), g_v.fw * 4, g_v.w, g_v.h, 1);
}

void HdView_BeginUi(uint8 *pixels, int pitch) {
  if (!g_v.on)
    return;
  int fw = g_v.fw, fh = g_v.fh;
  bool iris = HdFx_IrisCovering();
  for (int y = 0; y < fh; y++)
    memcpy(g_v.scene + y * fw, pixels + y * pitch, fw * 4);
  DrawHud(g_zenv.ppu, iris);
  for (int y = 0; y < fh; y++) {
    uint32 *row = (uint32 *)(pixels + y * pitch), *base = g_v.base + y * fw;
    const uint32 *bg3 = g_v.bg3 + y * fw;
    bool hud = g_zenv.ppu->bg3OutHudTop[y] != kNoHud;
    for (int x = 0; x < fw; x++) {
      int sx = x, sy = y;
      HdView_ToScene(&sx, &sy);
      uint32 c = g_v.scene[sy * fw + sx];
      row[x] = base[x] = c;
      if (hud || bg3[x] >> 24 != kPpuLayerHud)
        continue;
      row[x] = HudShade(bg3[x], sx, sy, iris);
      base[x] = kUiPixel | (~row[x] & 0xffffff);  // never the same: always taken by HdView_EndUi
    }
  }
  HdFx_DialogGlass(pixels, pitch, fw, fh);
}

// The band of the modern dialogues mixed over the pixel (PxBlend, hd_hud.c)
static bool IsBand(uint32 old, uint32 now) {
  for (int s = 0; s < 24; s += 8) {
    int want = ((old >> s & 255) * (256 - kHdTextBandAlpha) + (kHdTextBandColor >> s & 255) * kHdTextBandAlpha) >> 8;
    if (abs((int)(now >> s & 255) - want) > 1)
      return false;
  }
  return true;
}

void HdView_EndUi(uint8 *pixels, int pitch) {
  if (!g_v.on)
    return;
  int fw = g_v.fw, fh = g_v.fh, n = fw * fh;
  for (int y = 0; y < fh; y++)
    memcpy(g_v.pic + y * fw, pixels + y * pitch, fw * 4);
  uint32 band = (uint32)kHdTextBandAlpha << 24;
  for (int s = 0; s < 24; s += 8)
    band |= ((kHdTextBandColor >> s & 255) * kHdTextBandAlpha >> 8) << s;
  for (int i = 0; i < n; i++) {
    uint32 c = g_v.pic[i], b = g_v.base[i];
    g_v.ui[i] = !((c ^ b) & 0xffffff) ? 0 : (b >> 24 != kUiPixel >> 24 && IsBand(b, c)) ? band : c | 0xff000000;
  }
  for (int y = 0; y < fh; y++)
    memcpy(pixels + y * pitch, g_v.scene + y * fw, fw * 4);
}

const uint32 *HdView_Crop(const uint8 *pixels, int pitch) {
  if (!g_v.on)
    return NULL;
  for (int y = 0; y < g_v.h; y++)
    memcpy(g_v.crop + y * g_v.w, pixels + (g_v.y + y) * pitch + g_v.x * 4, g_v.w * 4);
  return g_v.crop;
}

const uint32 *HdView_Ui(void) {
  return g_v.on ? g_v.ui : NULL;
}

const uint32 *HdView_Frame(void) {
  return g_v.on ? g_v.pic : NULL;
}
