// HD-2D view: draws the game world as a lit 3D miniature with upright pixel art figures.
#include "third_party/gl_core/gl_core_3_1.h"

#include <functional>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "hd2d/clock.h"
#include "hd2d/weather.h"
#include <ctime>
#include "hd2d/drama.h"
#include "hd2d/settings.h"
#include "hd2d/hd2d.h"
#include "hd2d/notice.h"
#include "hd2d/scene.h"
#include "hd2d/seamless.h"
#define HD2D_FILTERS_CODE
#include "hd2d/filters.h"
#include "hd2d/shaders.h"
#include "hd2d/stage.h"
#include "hd2d/terrain.h"
extern "C" {
#include "src/assets.h"
#include "src/tile_detect.h"
}

namespace hd2d {
namespace {

// ------------------------------------------------------------------- math --
struct Vec3 { float x, y, z; };
Vec3 operator-(Vec3 a, Vec3 b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
Vec3 operator+(Vec3 a, Vec3 b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
Vec3 operator*(Vec3 a, float s) { return { a.x * s, a.y * s, a.z * s }; }
float Dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 Cross(Vec3 a, Vec3 b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
Vec3 Normalize(Vec3 a) { return a * (1.0f / std::sqrt(Dot(a, a))); }

struct Mat4 { float m[16]; };  // column major
Mat4 Mul(const Mat4 &a, const Mat4 &b) {
  Mat4 r{};
  for (int c = 0; c < 4; c++)
    for (int i = 0; i < 4; i++)
      for (int k = 0; k < 4; k++) r.m[c * 4 + i] += a.m[k * 4 + i] * b.m[c * 4 + k];
  return r;
}
Mat4 LookAt(Vec3 eye, Vec3 at, Vec3 up) {
  Vec3 f = Normalize(at - eye), s = Normalize(Cross(f, up)), u = Cross(s, f);
  return { { s.x, u.x, -f.x, 0, s.y, u.y, -f.y, 0, s.z, u.z, -f.z, 0, -Dot(s, eye), -Dot(u, eye), Dot(f, eye), 1 } };
}
// shift_x, shift_y: how far the lens is moved off the centre, 1 = half of the picture.
Mat4 Perspective(float tan_half, float aspect, float n, float f, float shift_x, float shift_y) {
  Mat4 r{};
  r.m[8] = -shift_x, r.m[9] = -shift_y;
  r.m[0] = 1 / (tan_half * aspect), r.m[5] = 1 / tan_half;
  r.m[10] = (f + n) / (n - f), r.m[11] = -1, r.m[14] = 2 * f * n / (n - f);
  return r;
}
Mat4 Ortho(float half_w, float half_h, float n, float f) {
  Mat4 r{};
  r.m[0] = 1 / half_w, r.m[5] = 1 / half_h, r.m[10] = -2 / (f - n), r.m[14] = -(f + n) / (f - n), r.m[15] = 1;
  return r;
}

// ------------------------------------------------------------- look & feel --
const float kUsualPitch = 41.0f * 3.14159f / 180;
float g_pitch = kUsualPitch;           // how steeply the camera looks down, the player can change it
const float kTanHalfFov = 0.206f;      // 23 degrees: a long lens keeps the miniature look, and the far end hardly wider than the near one
const float kDistance = 448.5f;
const float kSideDoor = 16;            // the same for one in a wall at the side
const float kSouthDoor = 0;            // and how far one sees him in one of the southern wall
const float kDoorTop = 16 * 1.22f, kDoorFront = 4;  // the lintel of a door in a northern wall: how high, and how far it stands out
const float kStretch = 1.22f;          // heights are exaggerated a little, the camera foreshortens them
// In a room of the height map the player may stand the walls up steeper than their drawn 45 degrees: all heights of the
// world grow with it, the figures stay as they are. Set for each picture.
float g_stretch = kStretch;
// Where something is that stands so high above ground of that height, both as drawn.
inline float Up(float ground, float own) { return ground * g_stretch + own * kStretch; }
// Upright cards turn towards the camera, all but this angle. They are as high in the picture then whatever its pitch is.
const float kUpright = 0.45f * kUsualPitch;
float CardLean() { return std::tan(g_pitch - kUpright); }
// The original draws what is in the air so many pixels higher. How high that is in the world depends on the camera.
float InTheAir() { return std::cos(kUsualPitch) / std::cos(g_pitch); }
const Vec3 kSunDir = Normalize({ -0.62f, 1.0f, 0.38f });
const int kShadowSize = 2048;

// ---------------------------------------------------------------- GL helpers --
class Shader {
public:
  Shader(const char *vs, const char *fs) {
    id_ = glCreateProgram();
    for (int i = 0; i < 2; i++) {
      GLuint s = glCreateShader(i ? GL_FRAGMENT_SHADER : GL_VERTEX_SHADER);
      const char *src = i ? fs : vs;
      glShaderSource(s, 1, &src, nullptr);
      glCompileShader(s);
      Check(s, false);
      glAttachShader(id_, s);
      glDeleteShader(s);
    }
    glLinkProgram(id_);
    Check(id_, true);
  }
  void Use() const { glUseProgram(id_); }
  void Set(const char *n, int v) const { glUniform1i(Loc(n), v); }
  void Set(const char *n, float v) const { glUniform1f(Loc(n), v); }
  void Set(const char *n, float x, float y) const { glUniform2f(Loc(n), x, y); }
  void Set(const char *n, Vec3 v) const { glUniform3f(Loc(n), v.x, v.y, v.z); }
  void Set(const char *n, const float (&v)[4]) const { glUniform4fv(Loc(n), 1, v); }
  void Set1(const char *n, const int *v, int count) const { if (count) glUniform1iv(Loc(n), count, v); }
  void Set4(const char *n, const float *v, int count) const { if (count) glUniform4fv(Loc(n), count, v); }
  void Set3(const char *n, const float *v, int count) const { if (count) glUniform3fv(Loc(n), count, v); }
  void Set2(const char *n, const float *v, int count) const { if (count) glUniform2fv(Loc(n), count, v); }
  void Set(const char *n, const Mat4 &m) const { glUniformMatrix4fv(Loc(n), 1, GL_FALSE, m.m); }
private:
  GLint Loc(const char *n) const { return glGetUniformLocation(id_, n); }
  static void Check(GLuint id, bool program) {
    GLint ok = 0;
    char log[2048] = "";
    program ? glGetProgramiv(id, GL_LINK_STATUS, &ok) : glGetShaderiv(id, GL_COMPILE_STATUS, &ok);
    if (ok) return;
    program ? glGetProgramInfoLog(id, sizeof(log), nullptr, log) : glGetShaderInfoLog(id, sizeof(log), nullptr, log);
    fprintf(stderr, "hd2d shader error: %s\n", log);
    exit(1);
  }
 public:
  GLuint id() const { return id_; }
 private:
  GLuint id_;
};

GLuint MakeTexture(int filter) {
  GLuint t;
  glGenTextures(1, &t);
  glBindTexture(GL_TEXTURE_2D, t);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  return t;
}

struct Target {
  GLuint fbo = 0, tex = 0;
  int w = 0, h = 0;
  void Resize(int nw, int nh, GLint format) {
    if (nw == w && nh == h) return;
    w = nw, h = nh;
    if (!fbo) glGenFramebuffers(1, &fbo), tex = MakeTexture(GL_LINEAR);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, format, w, h, 0, GL_RGBA, GL_FLOAT, nullptr);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
  }
  void Bind() const { glBindFramebuffer(GL_FRAMEBUFFER, fbo), glViewport(0, 0, w, h); }
};

void BindTex(int unit, GLuint tex) { glActiveTexture(GL_TEXTURE0 + unit), glBindTexture(GL_TEXTURE_2D, tex); }

uint32_t Rgba(uint16_t c) {
  uint32_t r = c & 31, g = c >> 5 & 31, b = c >> 10 & 31;
  return (r << 3 | r >> 2) | (g << 3 | g >> 2) << 8 | (b << 3 | b >> 2) << 16 | 0xff000000u;
}

// ------------------------------------------------------------- map texture --
// The whole area as one texture. Only cells whose tile, picture or palette
// changed are redrawn (animated water and flowers, cut grass, fades).
class MapTexture {
  // The shores at Zora's waterfall are drawn like those of all other ponds, only in other colours: blue instead of dark
  // earth. They get the usual ones, as dark as the rest while the picture is faded. [1]: for the tiles with the edge itself.
  uint16_t shore_pal_[2][128];
  static constexpr int kEdge = 10 << 10, kEdge2 = 2 << 5 | 14 << 10;
  void ShoreColours(const Hd2dScene &s) {
    static const int kFrom[][2] = {
      { kEdge, 6 | 6 << 5 | 6 << 10 }, { kEdge2, 6 | 6 << 5 | 6 << 10 }, { 4 | 8 << 5 | 20 << 10, 7 | 12 << 5 | 20 << 10 },
      { 12 | 16 << 5 | 26 << 10, 11 | 16 << 5 | 24 << 10 }, { 6 | 14 << 5 | 6 << 10, 7 | 15 << 5 | 7 << 10 } };
    int now = 0, full = 0;
    for (int i = 0; i < 128; i++)
      for (int k = 0; k < 15; k += 5) now += s.cgram[i] >> k & 31, full += s.full_colours[i] >> k & 31;
    memcpy(shore_pal_[0], pal_, sizeof(shore_pal_[0])), memcpy(shore_pal_[1], pal_, sizeof(shore_pal_[1]));
    for (int i = 0; i < 128; i++)
      for (int f = 0; f < 5; f++) {
        const int from = s.full_colours[i] & 0x7fff;
        if (from != kFrom[f][0]) continue;
        int to = kFrom[f][1];
        if ((s.cgram[i] & 0x7fff) != from && full) {
          const int faded = to;
          to = 0;
          for (int k = 0; k < 15; k += 5) to |= std::min(31, ((faded >> k & 31) * now + full / 2) / full) << k;
        }
        shore_pal_[1][i] = to;
        if (f < 4) shore_pal_[0][i] = to;
      }
  }
  bool ShoreTile(const Hd2dScene &s, uint16_t t) const {
    const uint16_t *c = chars_ + (t & 0x3ff) * 16;
    for (int k = 0; k < 64; k++) {
      const int y = k >> 3, b = k & 7;
      const int p = (c[y] >> b & 1) | (c[y] >> (8 + b) & 1) << 1 | (c[y + 8] >> b & 1) << 2 | (c[y + 8] >> (8 + b) & 1) << 3;
      const int rgb = s.full_colours[(t >> 10 & 7) * 16 + p] & 0x7fff;
      if (p && (rgb == kEdge || rgb == kEdge2)) return true;
    }
    return false;
  }

public:
  // spare: cells below the map, with drawings that are not complete on it
  void Update(const Hd2dScene &s, const std::vector<SpareCell> &spare, const std::vector<std::array<uint8_t, 64>> &painted) {
    Paint(s, spare, painted);
    Upload();
  }
  // Without the graphics card, so it can be done beside the game.
  void Paint(const Hd2dScene &s, const std::vector<SpareCell> &spare, const std::vector<std::array<uint8_t, 64>> &painted) {
    const int spare_h = s.w > 0 ? (int)spare.size() / s.w : 0;
    bool all = s.h + spare_h != rows_ || s.w != w_ || s.h != h_ || s.bg_tile_addr != addr_ || s.x0 != x0_ || s.y0 != y0_;
    if (all) {
      rows_ = s.h + spare_h, w_ = s.w, h_ = s.h, addr_ = s.bg_tile_addr, x0_ = s.x0, y0_ = s.y0;
      pixels_.assign(w_ * rows_ * 64, 0), words_.assign(w_ * rows_, 0), look_.assign(w_ * rows_, 0);
    }
    bool tile_changed[1024], pal_changed[8], any = all;
    for (int i = 0; i < 1024; i++) {
      for (int k = 0; k < 16; k++) line_[k] = s.vram[(addr_ + i * 16 + k) & 0x7fff];
      tile_changed[i] = memcmp(line_, chars_ + i * 16, 32) != 0;
      if (tile_changed[i]) memcpy(chars_ + i * 16, line_, 32), any = true;
    }
    for (int i = 0; i < 8; i++) {
      pal_changed[i] = memcmp(pal_ + i * 16, s.cgram + i * 16, 32) != 0;
      any |= pal_changed[i];
    }
    memcpy(pal_, s.cgram, sizeof(pal_));
    if (!any && version_ == s.map_version) return;
    version_ = s.map_version;
    if (s.falls) ShoreColours(s);
    int lo = rows_, hi = -1;
    for (int y = 0; y < rows_; y++) {
      for (int x = 0; x < w_; x++) {
        int i = y * w_ + x;
        const SpareCell *extra = y >= h_ ? &spare[i - h_ * w_] : nullptr;
        uint16_t t = extra ? extra->word : s.words[i];
        if (extra && extra->part == SpareCell::kPainted) {
          bool other = all || t != words_[i];
          for (int k = 0; k < 8; k++) other |= pal_changed[k];
          if (!other) continue;
          words_[i] = t;
          for (int k = 0; k < 64; k++) {
            const int c = painted[t - 1][k];
            pixels_[(y * 8 + (k >> 3)) * w_ * 8 + x * 8 + (k & 7)] = c ? Rgba(pal_[c]) : 0;
          }
          lo = std::min(lo, y), hi = std::max(hi, y);
          continue;
        }
        const uint8_t look_index = extra ? extra->look : s.look[i];
        // A neighbour keeps its tiles and colours, only its water moves along.
        const Hd2dLook *look = look_index ? &s.looks[look_index - 1] : nullptr;
        bool live = !look || (look->moves && (unsigned)((t & 0x3ff) - kHd2dMovingTile) < kHd2dMovingTiles);
        if (!all && t == words_[i] && look_index == look_[i] && !(live && tile_changed[t & 0x3ff]) && !(!look && pal_changed[t >> 10 & 7])) continue;
        words_[i] = t, look_[i] = look_index;
        const uint16_t *colours = look ? look->colours : pal_;
        if (s.falls && !look) colours = shore_pal_[ShoreTile(s, t)];
        DrawCell(x, y, t, live ? chars_ : look->chars, colours);
        // Only half of the outermost tile of a diagonal wall is wall. The rest is marked for the shader, which leaves it out.
        if (s.indoors && (t & 0x3ff) == 0x80 && !Hd2dHeightMap())
          for (int k = 0; k < 64; k++) {
            const int px = t & 0x4000 ? 7 - (k & 7) : k & 7, py = t & 0x8000 ? 7 - (k >> 3) : k >> 3;
            uint32_t &p = pixels_[(y * 8 + (k >> 3)) * w_ * 8 + x * 8 + (k & 7)];
            if (px + py < 7 && p) p = (p & 0xffffff) | 0xfe000000;
          }
        if (extra && extra->part != SpareCell::kWhole) {
          for (int k = 0; k < 64; k++) {
            uint32_t &p = pixels_[(y * 8 + (k >> 3)) * w_ * 8 + x * 8 + (k & 7)];
            const uint32_t r = p & 255, g = p >> 8 & 255, b = p >> 16 & 255;
            if (extra->part == SpareCell::kEmpty || (g > r && g > b)) p = 0;
          }
        }
        lo = std::min(lo, y), hi = std::max(hi, y);
      }
    }
    whole_ |= all;
    if (hi >= lo) from_ = to_ < from_ ? lo : std::min(from_, lo), to_ = std::max(to_, hi);
  }
  bool Upload(int most = 1 << 20) {  // so many rows at once. Returns whether all of them are there.
    if (to_ < from_) return true;
    const int lo = from_, hi = std::min(to_, from_ + most - 1);
    const bool all = whole_;
    from_ = hi + 1, whole_ = false;
    if (from_ > to_) from_ = 0, to_ = -1;
    drawn_ = true;
    if (!tex_) tex_ = MakeTexture(GL_NEAREST);
    glBindTexture(GL_TEXTURE_2D, tex_);
    if (all) glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w_ * 8, rows_ * 8, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, lo * 8, w_ * 8, (hi - lo + 1) * 8, GL_RGBA, GL_UNSIGNED_BYTE, &pixels_[lo * 8 * w_ * 8]);
    return to_ < from_;
  }
  // The falling water at Zora's waterfall: strands that run down, in the four colours it is drawn with.
  void Flow(const Hd2dScene &s, float time) {
    const int step = (int)(time * 20);
    if (!s.falls || w_ != s.w || !tex_ || (step == flow_step_ && !drawn_)) return;
    flow_step_ = step, drawn_ = false;
    static const int kShades[4] = { 6 | 9 << 5 | 15 << 10, 7 | 12 << 5 | 21 << 10, 11 | 16 << 5 | 24 << 10, 14 | 22 << 5 | 30 << 10 };
    auto noise = [](int a, int b) {
      uint32_t h = a * 374761393u + b * 668265263u;
      h = (h ^ (h >> 13)) * 1274126177u;
      return ((h ^ (h >> 16)) & 0xffff) / 65536.0f;
    };
    auto shade = [&](int x, int y) {  // y: how far below the edge
      const int wide = (x + (noise(x >> 2, 8) < 0.5f)) >> 1, slow = (int)(noise(x >> 3, 5) * 9);
      float v = 0.22f * noise(wide, 1) + 0.22f * noise(x >> 2, 2) + 0.16f * noise(x, 9);
      const int at = y - step * (noise(wide, 3) < 0.5f ? 2 : 3) + (int)(noise(wide, 4) * 64);
      v += 0.50f * noise(wide + 7000, (int)std::floor(at / (6.0f + 5 * noise(wide, 6))));
      const int veil = y - step * 2 + slow;  // broad waves that run through all strands
      v += 0.16f * noise(x >> 3, (int)std::floor(veil / 14.0f) + 900);
      v += y > 24 ? 0.05f * ((y - 24) >> 1) : y < 13 ? 0.06f : 0;
      return v > 0.93f ? 3 : v > 0.72f ? 2 : v > 0.47f ? 1 : 0;
    };
    int lo = h_, hi = -1;
    auto upload = [&] {
      if (hi >= lo) glTexSubImage2D(GL_TEXTURE_2D, 0, 0, lo * 8, w_ * 8, (hi - lo + 1) * 8, GL_RGBA, GL_UNSIGNED_BYTE, &pixels_[lo * 8 * w_ * 8]);
      lo = h_, hi = -1;
    };
    glBindTexture(GL_TEXTURE_2D, tex_);
    for (int y = 0; y < h_; y++) {
      bool any = false;
      for (int x = 0; x < w_; x++) {
        const uint16_t t = s.words[y * w_ + x];
        const int tile = t & 0x3ff;
        if ((tile != 0x1cb && tile != 0x1cc) || s.look[y * w_ + x]) continue;
        const int row = tile == 0x1cb ? 1 : y > 0 && (s.words[(y - 1) * w_ + x] & 0x3ff) == 0x1cc ? 3 : 2;
        const uint16_t *c = chars_ + tile * 16, *full = s.full_colours + (t >> 10 & 7) * 16, *now = pal_ + (t >> 10 & 7) * 16;
        uint32_t colours[4] = {};
        int index[16];
        for (int p = 0; p < 16; p++) {
          index[p] = -1;
          for (int k = 0; k < 4 && p; k++)
            if ((full[p] & 0x7fff) == kShades[k]) index[p] = k, colours[k] = Rgba(now[p]);
        }
        if (!colours[0] || !colours[1] || !colours[2] || !colours[3]) continue;
        any = true;
        for (int py = 0; py < 8; py++) {
          const int sy = t & 0x8000 ? 7 - py : py;
          for (int px = 0; px < 8; px++) {
            const int b = t & 0x4000 ? px : 7 - px;
            const int p = (c[sy] >> b & 1) | (c[sy] >> (8 + b) & 1) << 1 | (c[sy + 8] >> b & 1) << 2 | (c[sy + 8] >> (8 + b) & 1) << 3;
            if (index[p] < 0) continue;
            const bool edge = row == 1 && py < 4 && index[p] >= 2;  // the drawn edge stays
            pixels_[(y * 8 + py) * w_ * 8 + x * 8 + px] = colours[edge ? index[p] : shade(x * 8 + px, row * 8 + py)];
          }
        }
      }
      if (any) lo = std::min(lo, y), hi = y;
      else upload();
    }
    upload();
  }
  GLuint tex() const { return tex_; }
  uint32_t CellColour(int cell) const { return pixels_[(cell / w_ * 8 + 1) * w_ * 8 + cell % w_ * 8 + 1]; }
private:
  void DrawCell(int cx, int cy, uint16_t t, const uint16_t *chars, const uint16_t *colours) {
    const uint16_t *src = chars + (t & 0x3ff) * 16, *pal = colours + (t >> 10 & 7) * 16;
    for (int y = 0; y < 8; y++) {
      int row = t & 0x8000 ? 7 - y : y;
      uint32_t bits = src[row] | (uint32_t)src[row + 8] << 16;
      uint32_t *d = &pixels_[(cy * 8 + y) * w_ * 8 + cx * 8];
      for (int x = 0; x < 8; x++) {
        int k = t & 0x4000 ? x : 7 - x;
        int p = (bits >> k & 1) | (bits >> (k + 8) & 1) << 1 | (bits >> (k + 16) & 1) << 2 | (bits >> (k + 24) & 1) << 3;
        d[x] = p ? Rgba(pal[p]) : 0;
      }
    }
  }
  int rows_ = 0, w_ = 0, h_ = 0, addr_ = -1, x0_ = 0, y0_ = 0;
  uint32_t version_ = 0;
  uint16_t chars_[1024 * 16] = {}, pal_[128] = {}, line_[16];
  std::vector<uint32_t> pixels_;
  std::vector<uint16_t> words_;
  std::vector<uint8_t> look_;
  int flow_step_ = -1;
  int from_ = 0, to_ = -1;  // rows that are painted, but not on the graphics card yet
  bool whole_ = false;
  bool drawn_ = false;  // since the last call of Flow
  GLuint tex_ = 0;
};

#include "hd2d/effects.h"
#include "hd2d/stage_draw.h"

static float Fract(float v) { return v - std::floor(v); }
// ---------------------------------------------------------- the areas ahead --
// All that is made for one area.
struct Ground {
  Terrain terrain;
  MapTexture map;
  GLuint vao = 0, vbo = 0;
  size_t sent = 0;      // so many vertices are on the graphics card
  bool Sent() const { return sent >= terrain.vertices().size(); }
  void Send(size_t most = SIZE_MAX) {  // from there on. A dense wood takes 180 MB, too much for one picture
    const auto &v = terrain.vertices();
    const size_t n = std::min(most, v.size() - std::min(sent, v.size()));
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    if (!sent) glBufferData(GL_ARRAY_BUFFER, v.size() * sizeof(Vertex), n == v.size() ? v.data() : nullptr, GL_DYNAMIC_DRAW);
    if (sent || n < v.size()) glBufferSubData(GL_ARRAY_BUFFER, sent * sizeof(Vertex), n * sizeof(Vertex), v.data() + sent);
    sent += n;
  }
};

// The shape of an area takes a tenth of a second to build. With an overworld without stops that must not happen when Link
// steps over a border, so another thread builds the areas close by in time. The one he has left stays here too.
class Ahead {
public:
  ~Ahead() { Wait(); }
  // Once in each picture, never much at a time.
  void Work(const Hd2dScene &s, float pitch, const Ground *in_use) {
    if (thread_.joinable()) {
      if (!done_) return;
      Wait();
    }
    if (busy_) {
      if (!busy_->ground.Sent()) busy_->ground.Send(100000); else if (busy_->ground.map.Upload(48)) busy_ = nullptr;
      return;
    }
    int areas[4];
    const int count = Hd2dScene_Ahead(areas);
    for (int i = 0; i < count; i++) {
      const int a = areas[i];
      bool ready = false;
      for (Slot &slot : slots_)
        if (slot.ground.terrain.BuiltFor((a & 7) * 512 - kHd2dMargin * 8, (a >> 3) * 512 - kHd2dMargin * 8, (kOverworldMapIsSmall[a] ? 64 : 128) + 2 * kHd2dMargin, s.dark_world) && !Turned(slot, pitch))
          ready = true, slot.used = ++now_;
      if (ready) continue;
      Slot *old = nullptr;
      for (Slot &slot : slots_) if (&slot.ground != in_use && (!old || slot.used < old->used)) old = &slot;
      old->used = ++now_;
      if (!scene_) scene_.reset(new Hd2dScene());
      Hd2dScene_CaptureAhead(scene_.get(), a);
      done_ = false, busy_ = old;
      Ground *g = &old->ground;
      g->terrain.SetLeafPitch(pitch);
      thread_ = std::thread([this, g] {
        g->terrain.Build(*scene_), g->sent = 0;
        g->map.Paint(*scene_, g->terrain.spare(), g->terrain.painted());
        done_ = true;
      });
      return;
    }
  }
  // Exchanges `now` for the one of scene s, if it is here. Small differences are put right. Returns where the old one is, or nullptr.
  Ground *Take(const Hd2dScene &s, Ground &now, float pitch) {
    if (!s.open_world || s.grove || s.falls) return nullptr;
    if (busy_ && scene_->x0 == s.x0 && scene_->y0 == s.y0 && scene_->w == s.w) Wait();
    for (Slot &slot : slots_) {
      Terrain &t = slot.ground.terrain;
      if ((thread_.joinable() && &slot == busy_) || !t.BuiltFor(s.x0, s.y0, s.w, s.dark_world)) continue;
      std::vector<std::pair<int, int>> changed;
      const bool same = !Turned(slot, pitch) && t.Same(s), fits = same || (!Turned(slot, pitch) && t.Clear(s, &changed));
      if (getenv("HD2D_DEV") && !same) printf("ahead: area at %d,%d is different (%d)\n", s.x0, s.y0, fits ? 0 : t.refused_);
      if (!fits) { t = Terrain(); return nullptr; }
      if (!same) slot.ground.sent = 0;
      if (!slot.ground.Sent()) slot.ground.Send();
      std::swap(slot.ground, now);
      slot.used = ++now_;
      if (busy_ == &slot) busy_ = nullptr;
      return &slot.ground;
    }
    if (s.open_world && getenv("HD2D_DEV")) printf("ahead: area at %d,%d was not ready\n", s.x0, s.y0);
    return nullptr;
  }
  void Wait() { if (thread_.joinable()) thread_.join(); }  // Terrain::Build must not run twice at a time
  void Init(void (*mesh)(GLuint, GLuint)) {
    for (Slot &slot : slots_) glGenVertexArrays(1, &slot.ground.vao), glGenBuffers(1, &slot.ground.vbo), mesh(slot.ground.vao, slot.ground.vbo);
  }
private:
  struct Slot { Ground ground; unsigned used = 0; };
  static bool Turned(const Slot &slot, float pitch) { return slot.ground.terrain.leaves() && std::fabs(slot.ground.terrain.leaf_pitch() - pitch) > 0.001f; }
  Slot slots_[3], *busy_ = nullptr;  // two may be close at a time. busy_: is being built, or waits to be sent
  std::unique_ptr<Hd2dScene> scene_;
  std::thread thread_;
  std::atomic<bool> done_{ false };
  unsigned now_ = 0;
};

// ---------------------------------------------------------------- renderer --
class Renderer {
public:
  bool Draw(GLuint flat_tex, int flat_w, int flat_h, GLuint target, int width, int height);
  void Toggle() { enabled_ = !enabled_; ShowNotice(enabled_); }
  void ToggleFilters() { filters_ = !filters_; if (!getenv("CLEAN")) ShowFilterNotice(filters_); }
  void ToggleEffects() { effects_on_ = !effects_on_; ShowEffectNotice(effects_on_); }
  bool Rung(float x, float y) const { return terrain_.Rung(x, y); }
  ~Renderer() { if (builder_.joinable()) builder_.join(); }
  void Prepare(const Hd2dScene &s) {
    ahead_.Wait();  // Terrain::Build must not run twice at a time
    if (builder_.joinable()) builder_.join();
    built_ = false, asked_for_ = 0, take_ = 0, loaded_ = 0;
    next_terrain_.SetLeafPitch((41.0f + g_hd2d_prefs.angle) * 3.14159f / 180);
    builder_ = std::thread([this, &s] {
      next_terrain_.Build(s);
      next_.map.Paint(s, next_terrain_.spare(), next_terrain_.painted());
      built_ = true;
    });
  }
  bool Prepared() {
    if (window_time_ < 0.5f) return false;  // around the camera nothing of the old area is missing until it is half way
    if (g_hd2d_dev_tick >= 0) {  // for films and checks always after the same time
      if (++asked_for_ < 12) return false;
      if (builder_.joinable()) builder_.join();
    }
    return built_ && Load(g_hd2d_dev_tick >= 0);
  }
  // Brings it to the graphics card, in small parts so that no picture takes longer for it. Returns whether all of it is there.
  bool Load(bool all) {
    const auto &v = next_terrain_.vertices();
    const size_t size = v.size() * sizeof(Vertex), part = 3 << 20;
    glBindBuffer(GL_ARRAY_BUFFER, next_.vbo);
    if (!loaded_) glBufferData(GL_ARRAY_BUFFER, size, nullptr, GL_DYNAMIC_DRAW);
    do {
      if (loaded_ < size) {
        const size_t n = std::min(part, size - loaded_);
        glBufferSubData(GL_ARRAY_BUFFER, loaded_, n, (const char *)v.data() + loaded_), loaded_ += n;
      } else if (next_.map.Upload(48)) { next_.sent = v.size(); return true; }
    } while (all);
    return false;
  }
  void TakePrepared(uint32_t version) {
    if (builder_.joinable()) builder_.join();
    glActiveTexture(GL_TEXTURE0), Load(true);
    take_ = version;
  }
  float Winter() const { return season_.winter; }
  bool IsOn(int what) const { return what == 0 ? enabled_ : what == 1 ? filters_ : effects_on_; }
  void SetEnabled(bool on, bool now) { enabled_ = on; if (now) mix_ = on ? 1 : 0; instant_ = now; }
private:
  void Init();
  void UploadSprites(const Hd2dScene &s, const Mat4 &vp, int width, int height);
  void UploadHud(const Hd2dScene &s);
  bool DrawClock(const Hd2dScene &s, uint32_t *px);
  bool clock_on_ = false;
  void UploadCover(const Hd2dScene &s);
  void DrawGeometry(const Shader &sh);
  void DrawFading(const Shader &sh);
  void DrawFront(const Shader &sh, const GLint *first, const GLsizei *count);
  void LookForLink(const Shader &sh);
  void DrawRain(const Mat4 &vp, const Vec3 &at, float time, int rw, int rh, float much = 1, float slant = 0.22f, float light = 1);
  Weather weather_{};
  void DrawMotes(const Mat4 &vp, const Vec3 &at, float time, int rh);
  void DrawSpray(const Hd2dScene &s, const Mat4 &vp, float time, int rw, int rh);
  GLuint PostEffects(int rw, int rh, float aspect, float link_z);
  void DrawSprites(bool scene);
  void DrawWarp(const Hd2dScene &s, int rw, int rh, const float (&ring)[4]);
  void Pass(const Target &t) { t.Bind(); glDrawArrays(GL_TRIANGLES, 0, 3); }
  static void SetupMesh(GLuint vao, GLuint vbo);

  bool ready_ = false, enabled_ = true, instant_ = false;
  float bloom_from_ = 1.5f;  // how bright something must be to shine
  bool filters_ = false, effects_on_ = true;
  Effects effects_, season_air_;
  Season season_{};
  bool bumped_ = false;
  float air_ = 0;    // and for desert (above 0) and swamp
  float soft_x_ = 0, soft_y_ = 0;  // where the camera is on its way after the game's
  float meadow_ = 0;  // and for the wet meadows around the watergate
  int realm_ = 0;  // the mood of the dark world whose light is on, and how far it has come
  float realm_mix_ = 0;
  int realm_old_ = 0;  // the one before it, and how much of its light is left
  float old_mix_ = 0, drift_ = 0;  // drift_: how long everything goes on to change slowly after a way into another area
  float peak_ = 0;   // the same for Death Mountain, below 0 in the dark world
  float gloom_ = 0;  // how far the light of the spell on the woods has come
  float mix_ = 0;
  StageView stage_view_;
  Hd2dScene *land_ = nullptr;  // behind the title
  bool in_land_ = false;
  float land_shown_ = 0;
  Shader *shadow_sh_, *scene_sh_, *ao_sh_, *blur_sh_, *bright_sh_, *dof_sh_, *final_sh_, *mote_sh_, *rain_sh_, *sky_sh_, *warp_sh_;
  Ground ground_;
  Terrain &terrain_ = ground_.terrain;
  Ahead ahead_;
  Ground *fades_ = nullptr;      // the ground of the area he has just left, how far the new one has taken its place, and how much lower it counts its heights
  float new_share_ = 1, fades_level_ = 0;
  float cover_share_ = 0, rain_share_ = 0;  // the drawing over everything and the rain come and go slowly on the open overworld
  struct { float mix, x, y, fixed[3]; bool figures; } cover_ = {};
  int drift_mood_ = 0;
  uint32_t terrain_version_ = 0;
  // The next area, made by another thread while the game runs on.
  Ground next_;
  Terrain &next_terrain_ = next_.terrain;
  std::thread builder_;
  std::atomic<bool> built_{ false };
  size_t loaded_ = 0;         // so many bytes of it are on the graphics card
  int asked_for_ = 0;         // how often somebody has asked if it is ready
  uint32_t take_ = 0;         // the version of the map it was made for, 0: nothing to take
  struct Pose { float x, y, dist, side, up; } pose_ = {}, pose_from_ = {};  // of the camera: now, and when Link left the last area
  float live_[2] = {}, live_step_[2] = {}, slip_[2] = {};  // where it would be without the way there, and what it still has to catch up
  GLuint empty_vao_, spr_vao_, spr_vbo_, mote_vao_, mote_vbo_, rain_vao_, rain_vbo_;
  int spr_count_ = 0, ghosts_ = 0, cloak_count_ = 0, crown_first_ = 0, crown_count_ = 0;  // the last ones are ghosts, and after them Link below the cape
  Shader *cloak_sh_;
  GLuint behind_ = 0;            // a copy of the picture without him
  float cloak_ = 0, cloak_from_[2] = {}, cloak_moves_ = 0, cloak_x_ = 0, cloak_y_ = 0;  // how far it has taken effect, his picture in the texture, how much he moves
  float cloak_time_ = 0;
  // Fires and magic that light up what is around them, and the figures that cast shadows in that light.
  enum { kLamps = 10, kCasts = 12 };
  float link_x_ = 0, link_z_ = 0;
  int num_lamps_ = 0, num_casts_ = 0, num_dots_ = 0;
  float dot_[24][4];
  float lamp_[kLamps][4], lamp_colour_[kLamps][3], lamp_at_[kLamps][2], cast_[kCasts][4], casts_top_ = 0;
  uint8_t lamp_seen_[kLamps][Terrain::kSeen * Terrain::kSeen];
  int lamp_cell_[kLamps][3] = {};
  GLuint lamp_tex_ = 0;
  DayLight day_{ { 1, 1, 1 }, 1, { -0.62f, 1, 0.38f }, 1, 0 };
  float torchlight_ = 0;  // how much darker a room with torches is away from them
  void GatherLamps(const Hd2dScene &s, float time, float dt);
  void SetLamps(const Shader &sh);
  // The spells of the medallions, see Hd2dSpell.
  static constexpr int kKeySize = 1024;
  struct Key { float x = 0, y = 0, z = 0, reach = 1, colour[3] = {}; bool live = false; } key_[kHd2dKeys];
  float key_at_[kHd2dKeys][4] = {}, key_colour_[kHd2dKeys][3] = {};
  Mat4 key_mat_[kHd2dKeys] = {};
  bool keys_on_ = false;
  float spell_dark_ = 0;
  int spell_kind_ = 0, spell_phase_ = -1;
  struct { bool on; float x, y; } fire_[kHd2dMaxFires] = {};
  float fire_time_ = 0;
  struct Ring { float x, z, old, speed, power; Vec3 colour; };
  std::vector<Ring> rings_;
  // Who stands in shallow water, and the rings he leaves on it.
  struct Wader { float x, y, from_x, from_y, still; bool here; };
  struct Ripple { float x, y, old, power; };
  std::vector<Wader> waders_;
  std::vector<Ripple> ripples_;
  std::vector<uint32_t> cover_px_;
  bool InPool(const Hd2dScene &s, float x, float y) const;
  void MoveRipples(float dt);
  float ice_ = 0;  // how far the shallow water is frozen
  struct Track { float x, y, way, old, stay; bool sand; int size; };  // size: 0 like Link, 1 small, 2 large
  struct Lung { float x = 0, y = 0, fast = 0, next = 0; bool here = false; } lungs_[17];  // the same ones: how fast they go, and when they breathe out
  uint32_t breath_ = 0;
  void MoveBreath(const Hd2dScene &s, float time, float dt);
  struct Walker { float x = 0, y = 0, press_x = 0, press_y = 0; bool here = false, left = false; } walkers_[17];  // the enemies and people, and Link; where their last step was
  void Step(const Hd2dScene &s, int who, float x, float y, int size);
  void Tread(int who, float x, float y);
  // Snow that fire melted: it stays away for a while and then comes back. In autumn the place where a blast blew the leaves away.
  struct Thaw { float x, y, g, r, deep, stay, old; bool blast; };
  static constexpr int kThaws = 24;
  std::vector<Thaw> thaws_;
  bool thaw_dark_ = false, burst_[kHd2dShots] = {}, burst_foe_[16] = {};
  static float Left(const Thaw &t) {
    const float f = std::min(std::max((t.old / t.stay - 0.15f) / 0.85f, 0.0f), 1.0f);
    return t.deep * std::min(t.old * 3, 1.0f) * (1 - f * f * (3 - 2 * f));
  }
  void Melt(float x, float y, float r, float deep, float stay, bool blast);
  void MoveThaws(const Hd2dScene &s, float dt, float time);
  std::vector<Track> tracks_;  // Link's footprints
  bool track_dark_ = false;
  void MoveTracks(const Hd2dScene &s, float dt);
  struct Press { float x, y, way, old, in; };
  std::vector<Press> presses_;  // where Link has trodden down the high grass
  struct Scorch { float x, z, r, heat; bool frost = false; };
  struct Shot { int kind = 0; float x = 0, y = 0, z = 0; } shot_[kHd2dShots], foe_[16];
  int hit_[17] = {};
  float charge_ = 0, haze_ = 0;  // haze_: how thick the smoke is that the lights shine through
  float dazzled_ = 0;            // next to a blast the day looks darker for a moment
  bool grand_ = false;           // a medallion, not only a weapon
  std::vector<Scorch> scorch_;
  GLuint key_tex_ = 0, key_fbo_ = 0;
  Shader *mirror_figure_sh_ = nullptr, *mirror_breath_sh_ = nullptr, *mirror_sh_ = nullptr, *mirror_soft_sh_ = nullptr, *mirror_mix_sh_ = nullptr;
  Target mirror_, mirror_soft_;
  GLuint mirror_fbo_ = 0;
  float wet_ = 0;  // puddles: grow in the rain, dry up afterwards
  Shader *smoke_sh_ = nullptr, *copy_sh_ = nullptr, *shade_sh_ = nullptr;
  int shades_ = 0;  // vertices of the dark trails, the last ones of ghosts_
  Target smoke_;
  void Spell(const Hd2dScene &s, float time, float dt);
  void Weapons(const Hd2dScene &s, bool on, bool tick);
  void DrawKeyShadows();
  void SetKeys(const Shader &sh);
  void DrawMirror(const Mat4 &vp, const Vec3 &eye, const Vec3 &fwd, float time, int rw, int rh);
  void DrawSmoke(const Mat4 &vp, const Vec3 &eye, const Vec3 &fwd, float ground, float time, int rw, int rh);
  void MoveCloak(const Hd2dScene &s, float time, float dt);
  void DrawCloak(const Shader &then);
  // Something in front of Link opens a window around him.
  std::vector<GLint> link_first_;  // his triangles
  std::vector<GLsizei> link_count_;
  GLuint seen_[2] = {};            // queries: his pixels, and the hidden ones
  bool asked_ = false, hidden_ = false;
  bool in_log_ = false;            // or into a log without a way out
  bool in_mouth_ = false;          // Link climbs into a pipe
  float reveal_ = 0;               // how far it is open
  float view_top_ = 0, view_bottom_ = 0;
  GLuint cover_tex_ = 0;
  std::vector<uint16_t> cover_from_;  // what cover_tex_ was made of
  GLuint sprite_tex_, hud_tex_, shadow_fbo_, shadow_tex_;
  GLuint scene_fbo_ = 0, scene_color_, scene_aux_, scene_depth_;
  GLuint warp_fbo_ = 0, warp_color_, warp_aux_;
  int warp_w_ = 0, warp_h_ = 0;
  bool warp_ = false, nowhere_ = false;
  int scene_w_ = 0, scene_h_ = 0;
  Target ao_, ao2_, dof_, bloom_[3][2], fin_;
  float smooth_ground_ = 0;
  float brink_[2] = {};  // how much higher the southern border lies than Link, and how much lower the northern one
  bool have_brink_ = false;
  float link_h_ = 0, jump_left_ = 0, jump_front_ = 0;  // height of Link's feet, and what was left of his jump
  int jump_id_ = 0;
  bool have_ground_ = false;
  // The part of the overworld that may be seen: the area Link is in. Left, top, right, bottom.
  float window_[4] = {}, window_from_[4] = {}, window_to_[4] = {}, window_time_ = 1;
  bool have_window_ = false;
  float limit_[4] = {};  // how far the camera may go towards areas no way leads to
  float beyond_ = 0;
  bool have_limit_ = false;
  std::chrono::steady_clock::time_point start_, last_;
};

void Renderer::SetupMesh(GLuint vao, GLuint vbo) {
  glBindVertexArray(vao);
  glBindBuffer(GL_ARRAY_BUFFER, vbo);
  const int st = sizeof(Vertex);
  glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, st, (void *)offsetof(Vertex, x));
  glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, st, (void *)offsetof(Vertex, u));
  glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, st, (void *)offsetof(Vertex, nx));
  glVertexAttribPointer(3, 1, GL_FLOAT, GL_FALSE, st, (void *)offsetof(Vertex, material));
  glVertexAttribPointer(4, 1, GL_FLOAT, GL_FALSE, st, (void *)offsetof(Vertex, lean));
  glVertexAttribPointer(5, 4, GL_FLOAT, GL_FALSE, st, (void *)offsetof(Vertex, u0));
  glVertexAttribPointer(6, 1, GL_FLOAT, GL_FALSE, st, (void *)offsetof(Vertex, own));
  for (int i = 0; i < 7; i++) glEnableVertexAttribArray(i);
}

void Renderer::Init() {
  ready_ = true;
  start_ = last_ = std::chrono::steady_clock::now();
  shadow_sh_ = new Shader(kShadowVs, kShadowFs);
  scene_sh_ = new Shader(kSceneVs, kSceneFs);
  ao_sh_ = new Shader(kScreenVs, kAoFs);
  smoke_sh_ = new Shader(kScreenVs, kSmokeFs);
  copy_sh_ = new Shader(kScreenVs, "#version 330 core\nin vec2 uv; layout(location=0) out vec4 o; uniform sampler2D uTex; void main() { o = vec4(texture(uTex, uv).rgb, 0); }");
  blur_sh_ = new Shader(kScreenVs, kBlurFs);
  bright_sh_ = new Shader(kScreenVs, kBrightFs);
  dof_sh_ = new Shader(kScreenVs, kDofFs);
  final_sh_ = new Shader(kScreenVs, kFinalFs);
  mote_sh_ = new Shader(kMoteVs, kMoteFs), rain_sh_ = new Shader(kRainVs, kRainFs), sky_sh_ = new Shader(kScreenVs, kFarSkyFs);
  warp_sh_ = new Shader(kScreenVs, kWarpFs);
  cloak_sh_ = new Shader(kCloakVs, kCloakFs), shade_sh_ = new Shader(kShadeVs, kShadeFs);
  glGenVertexArrays(1, &empty_vao_);
  glGenVertexArrays(1, &ground_.vao), glGenBuffers(1, &ground_.vbo), SetupMesh(ground_.vao, ground_.vbo), ahead_.Init(SetupMesh);
  glGenVertexArrays(1, &next_.vao), glGenBuffers(1, &next_.vbo), SetupMesh(next_.vao, next_.vbo);
  glGenVertexArrays(1, &spr_vao_), glGenBuffers(1, &spr_vbo_), SetupMesh(spr_vao_, spr_vbo_);

  float seeds[90 * 4];
  uint32_t r = 12345;
  for (float &f : seeds) r = r * 1664525u + 1013904223u, f = (r >> 8) / 16777216.0f;
  glGenVertexArrays(1, &mote_vao_), glGenBuffers(1, &mote_vbo_);
  glBindVertexArray(mote_vao_), glBindBuffer(GL_ARRAY_BUFFER, mote_vbo_);
  glBufferData(GL_ARRAY_BUFFER, sizeof(seeds), seeds, GL_STATIC_DRAW);
  glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 0, nullptr), glEnableVertexAttribArray(0);

  glGenVertexArrays(1, &rain_vao_), glGenBuffers(1, &rain_vbo_);
  glBindVertexArray(rain_vao_), glBindBuffer(GL_ARRAY_BUFFER, rain_vbo_);
  const int parts[3] = { 3, 2, 4 };
  for (int k = 0, from = 0; k < 3; from += parts[k++]) glVertexAttribPointer(k, parts[k], GL_FLOAT, GL_FALSE, 9 * sizeof(float), (void *)(from * sizeof(float))), glEnableVertexAttribArray(k);

  mirror_figure_sh_ = new Shader(kMirrorFigureVs, kMirrorFigureFs), mirror_breath_sh_ = new Shader(kMirrorBreathVs, kMirrorBreathFs), mirror_sh_ = new Shader(kScreenVs, kMirrorFs), mirror_soft_sh_ = new Shader(kScreenVs, kMirrorSoftFs), mirror_mix_sh_ = new Shader(kScreenVs, kMirrorMixFs);
  effects_.Init(rain_sh_, rain_vao_, rain_vbo_), season_air_.Init(rain_sh_, rain_vao_, rain_vbo_);
  sprite_tex_ = MakeTexture(GL_NEAREST), hud_tex_ = MakeTexture(GL_NEAREST);
  shadow_tex_ = MakeTexture(GL_LINEAR);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, kShadowSize, kShadowSize, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
  glGenTextures(1, &key_tex_), glBindTexture(GL_TEXTURE_2D_ARRAY, key_tex_);
  for (GLenum side : { GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T }) glTexParameteri(GL_TEXTURE_2D_ARRAY, side, GL_CLAMP_TO_EDGE);
  for (GLenum size : { GL_TEXTURE_MIN_FILTER, GL_TEXTURE_MAG_FILTER }) glTexParameteri(GL_TEXTURE_2D_ARRAY, size, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE), glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
  glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_DEPTH_COMPONENT24, 1, 1, kHd2dKeys, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
  glGenFramebuffers(1, &shadow_fbo_);
  glBindFramebuffer(GL_FRAMEBUFFER, shadow_fbo_);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, shadow_tex_, 0);
  glDrawBuffer(GL_NONE), glReadBuffer(GL_NONE);
}

bool Renderer::InPool(const Hd2dScene &s, float x, float y) const {
  if (terrain_.PoolAt(x, y)) return true;
  if (!s.cover_on || s.cover_dark || cover_px_.empty()) return false;
  const uint32_t c = cover_px_[((int)std::floor(y + s.cover_y) & 511) * 512 + ((int)std::floor(x + s.cover_x) & 511)];
  return c >> 24 == 0xc0;
}

constexpr size_t kTracks = 64;
void Renderer::Step(const Hd2dScene &s, int who, float x, float y, int size) {
  Walker &w = walkers_[who];
  const float dx = x - w.x, dy = y - w.y, d = std::hypot(dx, dy);
  if (d <= (size == 1 ? 6.0f : size == 2 ? 12.0f : 8.5f)) return;
  w.x = x, w.y = y;
  if (d > 40 || (who < 16 && tracks_.size() >= kTracks - 12)) return;  // some room is left for those of Link
  w.left = !w.left;
  const float side = (w.left ? 2.6f : -2.6f) * (size == 1 ? 0.8f : size == 2 ? 1.6f : 1.0f), tx = x - dy / d * side, ty = y - 2 + dx / d * side * 0.8f;
  const bool sand = (s.mood == kHd2dMood_Desert && terrain_.SandAt(tx, ty)) || terrain_.GrassAt(s, tx, ty, true) || (season_.winter > 0.6f && terrain_.GrassAt(s, tx, ty));  // or snow
  if (!sand && (g_hd2d_prefs.tracks < 2 || !terrain_.GrassAt(s, tx, ty))) return;
  if (tracks_.size() == kTracks) tracks_.erase(tracks_.begin());
  tracks_.push_back({ tx, ty, std::atan2(dy, dx), 0, (sand ? 5.0f : 3.0f) * (who < 16 ? 0.8f : 1.0f), sand, size });
}

// High grass that somebody walks through lies flat and slowly gets up again.
constexpr size_t kPresses = 96;
constexpr float kPressStay = 6.0f;  // seconds until it stands
void Renderer::Tread(int who, float x, float y) {
  Walker &w = walkers_[who];
  y -= 3;
  const float dx = x - w.press_x, dy = y - w.press_y, d = std::hypot(dx, dy);
  bool known = false;
  for (Press &p : presses_)  // where one stands it stays down
    if (std::hypot(p.x - x, p.y - y) < 4.5f) p.old = std::min(p.old, 0.3f), known = true;
  if (d >= 6.5f || known) w.press_x = x, w.press_y = y;
  if (known || d < 6.5f || (who < 16 && presses_.size() >= kPresses - 24)) return;
  if (!terrain_.HighGrassAt(x, y) && !terrain_.HighGrassAt(x - 5, y) && !terrain_.HighGrassAt(x + 5, y) && !terrain_.HighGrassAt(x, y - 5) && !terrain_.HighGrassAt(x, y + 5)) return;
  if (presses_.size() == kPresses) presses_.erase(presses_.begin());
  presses_.push_back({ x, y, d < 40 ? std::atan2(dy, dx) : 1.57f, 0, 0 });
}

void Renderer::Melt(float x, float y, float r, float deep, float stay, bool blast) {
  if (Effects::Sands(x, y)) return;
  for (Thaw &t : thaws_)
    if (t.r >= r && t.deep >= deep && std::hypot(t.x - x, t.y - y) < 0.45f * r) {  // it burns there again
      if (t.r == r) t.old = std::min(t.old, 0.34f);
      if (t.r == r || Left(t) >= deep) return;
    }
  if (thaws_.size() == kThaws) thaws_.erase(std::min_element(thaws_.begin(), thaws_.end(), [](const Thaw &a, const Thaw &b) { return Left(a) * a.r < Left(b) * b.r; }));
  thaws_.push_back({ x, y, terrain_.GroundAt(x, y), r, deep, stay, 0, blast });
}

void Renderer::MoveThaws(const Hd2dScene &s, float dt, float time) {
  for (Thaw &t : thaws_) t.old += dt;
  if (thaw_dark_ != s.dark_world) thaws_.clear(), thaw_dark_ = s.dark_world;
  thaws_.erase(std::remove_if(thaws_.begin(), thaws_.end(), [](const Thaw &t) { return t.old >= t.stay; }), thaws_.end());
  const bool snow = season_.winter > 0.05f, leaves = season_.autumn > 0.05f;
  auto blast = [&](float x, float y, bool big) {
    if (snow || leaves) Melt(x, y, big ? 78 : 46, 0.98f, big ? 50 : 38, true);
    if (!leaves || !effects_on_ || Effects::Sands(x, y)) return;
    const int all = big ? 170 : 115;
    for (int i = 0; i < all; i++) {  // they lie on grass and earth
      const float a = i * 2.39996f, r = (big ? 76 : 46) * std::sqrt((i + 0.5f) / all), lx = x + r * std::cos(a), ly = y + r * std::sin(a);
      if (terrain_.GrassAt(s, lx, ly) || terrain_.GrassAt(s, lx, ly, true)) season_air_.Whirl(lx, ly, x, y, big ? 1.5f : 1, time);
    }
  };
  for (int k = 0; k < kHd2dShots; k++) {
    const auto &w = s.weapons.shots[k];
    const bool bursts = w.kind == kHd2dShot_Bomb || w.kind == kHd2dShot_BigBomb;
    if (bursts && !burst_[k] && w.z < 28) blast(w.x, w.y, w.kind == kHd2dShot_BigBomb);
    burst_[k] = bursts;
    if (snow && w.kind == kHd2dShot_Fire) Melt(w.x, w.y, 11, 0.50f, 9, false);
    if (snow && w.kind == kHd2dShot_FireHit) Melt(w.x, w.y, 21, 0.85f, 18, false);
  }
  for (int k = 0; k < 16; k++) {
    const auto &f = s.weapons.foes[k];
    if (f.kind == kHd2dFoe_Blast && !burst_foe_[k]) blast(f.x, f.y, false);
    burst_foe_[k] = f.kind == kHd2dFoe_Blast;
  }
  if (snow && s.flame) Melt(s.flame_x, s.flame_y, 18, 0.62f, 13, false);
  if (snow && s.spell.kind == kHd2dSpell_Fire) for (const auto &f : s.spell.fires) if (f.on) Melt(f.x, f.y, 24, 0.90f, 24, false);
}

void Renderer::MoveTracks(const Hd2dScene &s, float dt) {
  for (Track &t : tracks_) t.old += dt;
  tracks_.erase(std::remove_if(tracks_.begin(), tracks_.end(), [](const Track &t) { return t.old >= t.stay; }), tracks_.end());
  for (Press &p : presses_) p.old += presses_.size() > kPresses * 3 / 4 ? dt * 2 : dt, p.in = std::min(p.in + dt * 9, 1.0f);
  presses_.erase(std::remove_if(presses_.begin(), presses_.end(), [](const Press &p) { return p.old >= kPressStay; }), presses_.end());
  if (s.indoors || s.nowhere || track_dark_ != s.dark_world) {
    tracks_.clear(), presses_.clear(), track_dark_ = s.dark_world;
    for (Walker &w : walkers_) w.here = false;
    return;
  }
  const bool prints = g_hd2d_prefs.tracks && !s.grove;
  if (!prints) tracks_.clear();
  float y[17], x[17];
  bool here[17] = {}, flies = s.caped;
  for (int i = 0; i < s.num_parts; i++) {
    const Hd2dPart &p = s.parts[i];
    if (p.figure < 0 || p.old || p.sheet) continue;
    const int kind = p.figure / 32 % 8, k = kind == kHd2dOwner_Link ? 16 : kind == kHd2dOwner_Sprite ? p.figure & 31 : 17;
    if (k > 16 || (k < 16 && !s.walks[k])) continue;
    if (k == 16) flies |= p.in_air, here[k] = true, x[k] = s.focus_x, y[k] = s.focus_y;
    else y[k] = here[k] ? std::max(y[k], p.base_y) : p.base_y, x[k] = s.walks_x[k], here[k] = true;
  }
  if (flies) here[16] = false;
  for (int k = 0; k < 17; k++) {
    Walker &w = walkers_[k];
    if (here[k] && !w.here) w.x = x[k], w.y = y[k], w.press_x = x[k] - 99, w.press_y = y[k];  // he has just come, or landed
    w.here = here[k];
    if (!here[k]) continue;
    const int size = k == 16 || s.walks[k] == 2 ? 0 : s.walks[k] == 1 ? 1 : 2;
    if (prints && !terrain_.InLog(x[k], y[k])) Step(s, k, x[k], y[k], size);
    Tread(k, x[k], y[k]);
  }
}

void Renderer::MoveBreath(const Hd2dScene &s, float time, float dt) {
  if (s.indoors || s.nowhere || season_.winter < 0.5f || !Hd2d_Shows(kHd2dFx_Details)) {
    for (Lung &l : lungs_) l.here = false;
    return;
  }
  float x[17], y[17], foot[17], sink[17];
  bool here[17] = {}, away = s.caped;
  for (int i = 0; i < s.num_parts; i++) {
    const Hd2dPart &p = s.parts[i];
    if (p.figure < 0 || p.old || p.sheet) continue;
    const int kind = p.figure / 32 % 8, k = kind == kHd2dOwner_Link ? 16 : kind == kHd2dOwner_Sprite ? p.figure & 31 : 17;
    if (k > 16 || (k < 16 && !s.breathes[k])) continue;
    if (!here[k] || p.base_y > foot[k] + sink[k]) foot[k] = p.foot_y, sink[k] = p.base_y - p.foot_y;
    if (k == 16) away |= p.in_air, here[k] = true, x[k] = s.focus_x, y[k] = s.focus_y;
    else y[k] = here[k] ? std::max(y[k], p.base_y) : p.base_y, x[k] = s.walks_x[k], here[k] = true;
  }
  if (away) here[16] = false;
  for (int k = 0; k < 17; k++) {
    Lung &l = lungs_[k];
    if (!here[k]) { l.here = false; continue; }
    if (!l.here) l = { x[k], y[k], 0, time + 0.4f + 2.4f * Fract(breath_++ * 0.618f), true };
    if (dt > 0) l.fast += (std::min(std::hypot(x[k] - l.x, y[k] - l.y) / dt, 200.0f) - l.fast) * std::min(dt * 6, 1.0f);
    l.x = x[k], l.y = y[k];
    if (l.fast > (k == 16 ? 12 : 48)) { l.next = std::max(l.next, time + 0.5f); continue; }  // who hurries has none, and gets his breath back first
    if (time < l.next && l.next < time + 9) continue;
    const int size = k == 16 ? 2 : s.breathes[k];
    l.next = time + 2.5f + 0.35f * (breath_++ % 4);
    season_air_.Breathe(l.x, l.y, size == 1 ? 6.0f : size == 2 ? 11.0f : 18.0f, s.heading[k], size == 1 ? 0.6f : size == 2 ? 1.0f : 1.4f, time, foot[k], sink[k]);
  }
}

void Renderer::MoveRipples(float dt) {
  for (Ripple &r : ripples_) r.old += dt;
  ripples_.erase(std::remove_if(ripples_.begin(), ripples_.end(), [](const Ripple &r) { return r.old >= 1.5f; }), ripples_.end());
  waders_.erase(std::remove_if(waders_.begin(), waders_.end(), [](const Wader &w) { return !w.here; }), waders_.end());
  for (Wader &w : waders_) {
    w.still += dt, w.here = false;
    const bool walks = std::hypot(w.x - w.from_x, w.y - w.from_y) >= 9;
    if (!walks && w.still < 0.85f) continue;
    if (ripples_.size() == 12) ripples_.erase(ripples_.begin());
    ripples_.push_back({ w.x, w.y, 0, walks ? 1.0f : 0.55f });
    w.from_x = w.x, w.from_y = w.y, w.still = 0;
  }
}

// The drawing of a figure, from `at` on within its half of the tiles.
static const uint16_t *PartTiles(const Hd2dScene &s, const Hd2dPart &p, int at) {
  at = (p.addr + at) & 0x7fff;
  const bool own = at >= kHd2dSheetAddr && at < kHd2dSheetAddr + 0x1000;  // the half that every area has for itself
  return own && p.sheet ? &s.sheets[p.sheet - 1].tiles[at - kHd2dSheetAddr] : own && p.old ? &s.old_figures[at - kHd2dSheetAddr] : &s.vram[at];
}

void Renderer::UploadSprites(const Hd2dScene &s, const Mat4 &vp, int width, int height) {
  // Screen pixels per pixel of a figure, a whole number.
  const float scale = std::max(std::round(height / (2 * kTanHalfFov * kDistance)), 1.0f);
  const int kCols = 16, kCellPx = 16, tw = kCols * kCellPx, stones_y = std::max((s.num_parts + kCols - 1) / kCols, 8) * kCellPx, cloak_top = stones_y + kHd2dMaxStones / 8 * 32, casts_top = cloak_top + 64, crown_top = casts_top + 3 * 64, th = crown_top + 64;
  static uint32_t px[256 * (kHd2dMaxParts + kHd2dMaxStones * 4 + 64 + 192 + 64)];
  memset(px, 0, tw * th * sizeof(px[0]));
  std::vector<Vertex> v, ghosts, shades, cloak;
  // Below the cape all pieces of Link are one picture, else each would have a rim of its own.
  auto under_cape = [&](const Hd2dPart &p) { return (s.caped || cloak_ > 0) && !s.warp && p.stone < 0 && !p.flat && p.figure >= 0 && p.figure / 32 % 8 == kHd2dOwner_Link; };
  float cape_x = 1e9f, cape_y = 1e9f;
  for (int i = 0; i < s.num_parts; i++)
    if (under_cape(s.parts[i])) cape_x = std::min(cape_x, s.parts[i].x), cape_y = std::min(cape_y, s.parts[i].y);
  cloak_from_[0] = 0, cloak_from_[1] = (float)cloak_top;
  // How close to the camera each part stands. Some reach further south than the feet, like a sword or the
  // foot of a step, and come closer for that. What the game draws in front of them must come along.
  // The original hides both travellers between doorways. Do not draw their shadows there either.
  auto between_rooms = [&](const Hd2dPart &p) {
    if (!s.room_scroll || p.figure < 0) return false;
    const int owner = p.figure / 32 % 8;
    return (owner == kHd2dOwner_Link || owner == kHd2dOwner_Follower) && !terrain_.FloorAt(p.foot_x, p.foot_y - 6);
  };
  std::vector<float> near(s.num_parts);
  auto ground = [&](const Hd2dPart &p, float y) { return p.in_air ? link_h_ : p.level_x >= 0 ? terrain_.GroundAt(p.level_x, p.level_y, p.below) : terrain_.FeetAt(p.foot_x, y, p.base_y, p.below); };
  for (int i = s.num_parts - 1; i >= 0; i--) {
    const Hd2dPart &p = s.parts[i];
    near[i] = p.base_y + ground(p, p.base_y);
    const bool under = p.below && terrain_.LowerAt(p.foot_x, p.base_y) != Terrain::kNothing;
    if (!p.in_air && p.level_x < 0 && !under) near[i] = std::max(near[i], terrain_.LadderFront(p.foot_x, p.base_y));
    for (int k = i + 1; k < s.num_parts && p.figure >= 0; k++)
      if (s.parts[k].figure == p.figure) { near[i] = std::max(near[i], near[k]); break; }
  }
  // Below the feet the drawings have a few empty rows. The shadows start at the lowest row one can see, or the figures
  // would seem to float. What really is in the air is drawn far above its place, there nothing changes.
  std::vector<float> gap(s.num_parts, 0);
  for (int i = 0; i < s.num_parts && (num_lamps_ || keys_on_ || s.lamp || terrain_.indoors()); i++) {
    const Hd2dPart &p = s.parts[i];
    if (p.figure < 0 || p.stone >= 0) continue;
    int first = 0;
    while (first < i && s.parts[first].figure != p.figure) first++;
    if (first < i) { gap[i] = gap[first]; continue; }
    float low = -1e9f;
    for (int k = i; k < s.num_parts; k++) {
      const Hd2dPart &q = s.parts[k];
      if (q.figure != p.figure || q.stone >= 0 || q.y + q.size <= low) continue;
      for (int y = q.size - 1; y >= q.hidden && q.y + y + 1 > low; y--) {
        const int sy = q.flip_y ? q.size - 1 - y : y;
        for (int sx = 0; sx < q.size; sx += 8) {
          const uint16_t *a = PartTiles(s, q, (((q.tile >> 4) + (sy >> 3)) & 15) << 8 | ((q.tile + (sx >> 3)) & 15) << 4 | (sy & 7));
          if (a[0] | a[8]) low = q.y + y + 1;
        }
      }
    }
    const float empty = p.foot_y - low;
    gap[i] = empty > 0 && empty <= 7 ? empty : 0;
  }
  link_first_.clear(), link_count_.clear(), in_log_ = false;
  // In water that is drawn as such the ring of the game goes: the legs end at the surface, and the water itself moves.
  std::vector<int> ring_of(s.num_parts, -1);
  for (int i = 0; i < s.num_parts && effects_on_; i++) {
    const Hd2dPart &r = s.parts[i];
    if (!r.ring || r.flip_x || r.figure < 0) continue;
    const float x = r.x + 8, y = r.foot_y - 5;
    if (!InPool(s, x, y)) continue;
    for (int k = 0; k < s.num_parts; k++)
      if (s.parts[k].figure == r.figure && (s.parts[k].order > r.order || s.parts[k].ring)) ring_of[k] = i;
    auto w = std::find_if(waders_.begin(), waders_.end(), [&](const Wader &w) { return !w.here && std::hypot(w.x - x, w.y - y) < 14; });
    if (w == waders_.end()) waders_.push_back({ x, y, x - 99, y, 0, true });
    else w->x = x, w->y = y, w->here = true;
  }
  num_casts_ = 0, casts_top_ = (float)casts_top;
  num_dots_ = 0;
  if (terrain_.indoors()) {
    int dot_figure[24];
    float left[24], right[24];
    for (int i = 0; i < s.num_parts; i++) {
      const Hd2dPart &p = s.parts[i];
      const int kind = p.figure < 0 ? 0 : p.figure / 32 % 8;
      if (between_rooms(p) || kind == 0 || p.stone >= 0 || p.flat || p.glows || p.spark || p.lies || p.ghost || p.whirl > 0 || p.in_air || kind == kHd2dOwner_Garnish || under_cape(p) || (s.deep_in && kind == kHd2dOwner_Link)) continue;
      int k = 0;
      while (k < num_dots_ && dot_figure[k] != p.figure) k++;
      if (k == 24) continue;
      if (k == num_dots_) {
        const float h = ground(p, p.foot_y);
        num_dots_++, dot_figure[k] = p.figure, left[k] = 1e9f, right[k] = -1e9f;
        dot_[k][0] = p.foot_x, dot_[k][1] = h, dot_[k][2] = p.foot_y - gap[i] + h - 1;
      }
      left[k] = std::min(left[k], p.x), right[k] = std::max(right[k], p.x + p.size);
    }
    for (int k = 0; k < num_dots_; k++) dot_[k][3] = std::min(std::max((right[k] - left[k]) * 0.44f + 2, 5.0f), 18.0f);
  }
  int cast_figure[kCasts];
  auto cast_of = [&](const Hd2dPart &p) {
    const int kind = p.figure < 0 ? 0 : p.figure / 32 % 8;
    if (p.stone >= 0 || p.flat || p.glows || p.spark || p.lies || p.ghost || p.wide || p.whirl > 0 || (kind != kHd2dOwner_Link && kind != kHd2dOwner_Sprite && kind != kHd2dOwner_Follower && kind != kHd2dOwner_Story) || under_cape(p)) return -1;
    for (int k = 0; k < num_casts_; k++) if (cast_figure[k] == p.figure) return k;
    const bool his = kind == kHd2dOwner_Link;
    if (!his && num_casts_ == kCasts) return -1;
    const float h = ground(p, p.foot_y);
    bool near_one = his || keys_on_ || (s.lamp && std::hypot(p.foot_x - s.focus_x, p.foot_y - s.focus_y) < 170);
    for (int k = 0; k < num_lamps_ && !near_one; k++) {
      const float far = std::hypot(p.foot_x - lamp_[k][0], p.foot_y + h - lamp_[k][2]);
      if (far < 7) return -1;  // it is the fire itself
      near_one = far < lamp_[k][3];
    }
    if (!near_one) return -1;
    const int k = his ? 0 : num_casts_++;
    cast_figure[k] = p.figure, cast_[k][0] = p.foot_x, cast_[k][1] = h, cast_[k][2] = p.foot_y - gap[&p - s.parts] + h, cast_[k][3] = 0;
    return k;
  };
  num_casts_ = 1, cast_figure[0] = -1, cast_[0][0] = cast_[0][1] = cast_[0][2] = -1e6f;  // the first one is always Link
  auto mine = [&](const Hd2dPart &p, int count = 6) {
    if (p.figure >= 0 && p.figure / 32 % 8 == kHd2dOwner_Link) link_first_.push_back((GLint)v.size() - count), link_count_.push_back(count);
  };
  for (int i = 0; i < s.num_parts; i++) {
    const Hd2dPart &p = s.parts[i];
    if (between_rooms(p)) continue;
    if (s.deep_in && p.figure >= 0 && p.figure / 32 % 8 == kHd2dOwner_Link) continue;
    int ox = i % kCols * kCellPx, oy = i / kCols * kCellPx;
    if (p.stone >= 0) {
      const int room = p.stone == kHd2dCrown ? 64 : 32;
      if (p.stone_x < 0 || p.stone_y < 0 || p.stone_x + p.size > room || p.stone_y + p.size > room) continue;
      ox = p.stone % 8 * 32 + p.stone_x, oy = (p.stone == kHd2dCrown ? crown_top : stones_y + p.stone / 8 * 32) + p.stone_y;
    }
    const uint16_t *pal = p.sheet ? s.sheets[p.sheet - 1].colours + (p.palette - 8) * 16 : (p.old ? s.old_colours : s.cgram) + p.palette * 16;
    for (int y = p.hidden; y < p.size; y++) {
      int sy = p.flip_y ? p.size - 1 - y : y;
      for (int x = 0; x < p.size; x++) {
        int sx = p.flip_x ? p.size - 1 - x : x;
        if (ring_of[i] >= 0) {
          const Hd2dPart &r = s.parts[ring_of[i]];
          const float across = (p.x + x + 0.5f - r.x - 8) / 8, down = p.y + y - r.y;
          const int surface = (int)std::floor(3.6f - 2.4f * across * across);
          if (p.ring) {  // only a line of foam where he touches the water
            if (down != surface || std::fabs(across) > 0.85f || ((int)(p.x + x) * 5 + r.tile * 3) % 7 == 0) continue;
            uint16_t foam = 0;
            for (int c = 1; c < 16; c++) {
              auto light = [](uint16_t v) { return (v >> 10 & 31) < (v & 31) + 6 || (v >> 10 & 31) < (v >> 5 & 31) + 2 ? 0 : (v & 31) + (v >> 5 & 31) * 2 + (v >> 10 & 31); };  // the light blue, not the white
              if (light(pal[c]) > light(foam)) foam = pal[c];
            }
            px[(oy + y) * tw + ox + x] = Rgba(foam);
            continue;
          }
          if (down >= surface && std::fabs(across) <= 1.3f) continue;
        }
        if (p.ring && ring_of[i] < 0) {  // the game ends it with straight sides, on the water it is an ellipse
          const float across = (sx - 7.5f) / 8.0f, down = (sy - 2.0f) / 5.6f;
          if (across * across + down * down > 1) continue;
        }
        int tile = (((p.tile >> 4) + (sy >> 3)) & 15) << 4 | ((p.tile + (sx >> 3)) & 15);
        const uint16_t *a = PartTiles(s, p, tile * 16 + (sy & 7));
        int k = 7 - (sx & 7);
        int c = (a[0] >> k & 1) | (a[0] >> (k + 8) & 1) << 1 | (a[8] >> k & 1) << 2 | (a[8] >> (k + 8) & 1) << 3;
        uint32_t &d = px[(oy + y) * tw + ox + x];
        if (!c || d) continue;  // the first of two pieces is in front
        uint16_t colour = pal[c];
        if (s.crystal && p.palette == 13) {  // the maiden shines through it
          const int cx = (int)(p.x + x - s.crystal_x), cy = (int)(p.y + y - s.crystal_y);
          if (cx >= 0 && cy >= 0 && cx < 64 && cy < 64) {
            const uint16_t *t = &s.vram[(s.cover_tile_addr + 0x3000 + kHd2dCrystalTile(cx >> 3, cy >> 3) * 16 + (cy & 7)) & 0x7fff];
            const int b = 7 - (cx & 7), n = (t[0] >> b & 1) | (t[0] >> (b + 8) & 1) << 1 | (t[8] >> b & 1) << 2 | (t[8] >> (b + 8) & 1) << 3;
            const uint16_t with = n ? s.cgram[7 * 16 + n] : 0;
            colour = std::min((colour & 31) + (with & 31), 31) | std::min((colour >> 5 & 31) + (with >> 5 & 31), 31) << 5 | std::min((colour >> 10 & 31) + (with >> 10 & 31), 31) << 10;
          }
        }
        if (p.leafy == 3 && season_.autumn > 0.02f) {  // a ripe apple is darker
          const float a = season_.autumn;
          colour = (uint16_t)((int)((colour & 31) * (1 - 0.26f * a)) | (int)((colour >> 5 & 31) * (1 - 0.42f * a)) << 5 | (int)((colour >> 10 & 31) * (1 - 0.40f * a)) << 10);
        }
        d = Rgba(colour);
      }
    }
    if (const int c = num_lamps_ || keys_on_ || s.lamp ? cast_of(p) : -1; c >= 0) {
      const int cu = (int)std::floor(p.x - p.foot_x + 32.5f), cv = (int)std::floor(p.y - p.foot_y + gap[i] + 60.5f);
      for (int y = 0; y < p.size; y++)
        for (int x = 0; x < p.size; x++)
          if (px[(oy + y) * tw + ox + x] && cu + x >= 0 && cu + x < 64 && cv + y >= 0 && cv + y < 64) px[(casts_top + c / 4 * 64 + cv + y) * tw + c % 4 * 64 + cu + x] = 0xffffffff;
    }
    const bool caped = under_cape(p);
    const int cape_u = caped ? (int)(p.x - cape_x) : 0, cape_v = caped ? (int)(p.y - cape_y) : 0;
    for (int y = 0; y < p.size && caped; y++)
      for (int x = 0; x < p.size; x++) {
        const uint32_t c = px[(oy + y) * tw + ox + x];
        if (!c || cape_u + x > 63 || cape_v + y > 63) continue;
        uint32_t &d = px[(cloak_top + cape_v + y) * tw + cape_u + x];
        if (!d) d = c;
      }
    if (p.stone >= 0) continue;
    if (p.whirl > 0) {  // it lies on the water and sinks towards its middle
      const float g = terrain_.GroundAt(p.whirl_x, p.whirl_y) + 0.3f, deep = 0.3f * p.whirl;
      const int kStep = 2;
      auto point = [&](int x, int y) {
        const float mx = p.x + x, my = p.y + y, dx = mx - p.whirl_x, dy = my - p.whirl_y, in = 1 - std::min(std::sqrt(dx * dx + dy * dy) / p.whirl, 1.0f), h = g - deep * in * in;
        return Vertex{ mx, h, my + h, (float)(ox + x), (float)(oy + y), 0, 0.3f, 1, kMatLoose, -9, (float)ox, (float)oy, (float)(ox + p.size), (float)(oy + p.size) };
      };
      for (int y = 0; y < p.size; y += kStep)
        for (int x = 0; x < p.size; x += kStep) {
          const Vertex a = point(x, y), b = point(x, y + kStep), c = point(x + kStep, y + kStep), d = point(x + kStep, y);
          v.insert(v.end(), { a, b, c, a, c, d });
        }
      continue;
    }
    if (p.lies) {
      const int kStep = 4;
      auto point = [&](int x, int y) {
        const float mx = p.x + x, my = p.y + y, h = terrain_.GroundAt(mx, my) + 0.8f;
        return Vertex{ mx, h, my + h, (float)(ox + x), (float)(oy + y), 0, 1, 0.3f, kMatLoose, -9, (float)ox, (float)oy, (float)(ox + p.size), (float)(oy + p.size) };
      };
      for (int y = 0; y < p.size; y += kStep)
        for (int x = 0; x < p.size; x += kStep) {
          const Vertex a = point(x, y), b = point(x, y + kStep), c = point(x + kStep, y + kStep), d = point(x + kStep, y);
          v.insert(v.end(), { a, b, c, a, c, d });
        }
      continue;
    }
    if (p.flat) {
      const float dot = std::max(std::floor(height / 224.0f), 1.0f), x0 = std::floor((width - 256 * dot) / 2) + (p.x - s.view_x + 128) * dot, y0 = std::floor((height - 224 * dot) / 2) + (p.y - s.view_y + 112) * dot;
      auto corner = [&](int x, int y) {
        return Vertex{ p.foot_x, 0, p.foot_y, (float)(ox + x), (float)(oy + y), (x0 + x * dot) / width * 2 - 1, 1 - (y0 + y * dot) / height * 2, -0.99f + p.order * 0.0001f, kMatSprite, 0, (float)ox, (float)oy, (float)(ox + p.size), (float)(oy + p.size) };
      };
      const Vertex a = corner(0, 0), b = corner(0, p.size), c = corner(p.size, p.size), d = corner(p.size, 0);
      v.insert(v.end(), { a, b, c, a, c, d });
      continue;
    }
    float z = near[i] + (127 - p.order) * 0.012f;
    float top = near[i] - p.y, bottom = top - p.size;
    if (caped) ox = cape_u, oy = cloak_top + cape_v;
    float u0 = ox, v0 = oy, u1 = ox + p.size, v1 = oy + p.size;
    std::vector<Vertex> &to_list = caped ? cloak : v;
    Vertex a{ p.x, top, z, u0, v0, 0, 0.3f, 1, kMatSprite, 0, u0, v0, u1, v1 }, b{ p.x, bottom, z, u0, v1, 0, 0.3f, 1, kMatSprite, 0, u0, v0, u1, v1 };
    Vertex c{ p.x + p.size, bottom, z, u1, v1, 0, 0.3f, 1, kMatSprite, 0, u0, v0, u1, v1 }, d{ p.x + p.size, top, z, u1, v0, 0, 0.3f, 1, kMatSprite, 0, u0, v0, u1, v1 };
    if (p.wide) a.material = b.material = c.material = d.material = kMatSprite + 0.05f;
    if (p.spark && !p.wide) a.material = b.material = c.material = d.material = kMatSprite + 0.01f;
    if (p.leafy && p.leafy < 3 && !p.wide) a.material = b.material = c.material = d.material = kMatSprite + (p.leafy == 2 ? 0.017f : 0.019f);
    if (p.glows) a.material = b.material = c.material = d.material = kMatSprite + 0.08f;
    a.lean = d.lean = p.base_y - p.y, b.lean = c.lean = p.base_y - p.y - p.size;
    // Place on the screen: the spot on the ground is seen by the camera, from there
    // on the figure is drawn as in the original.
    float fg = ground(p, p.foot_y), wx = p.foot_x, wy = fg * g_stretch, wz = p.foot_y + fg;
    float w = vp.m[3] * wx + vp.m[7] * wy + vp.m[11] * wz + vp.m[15];
    if (w < 40) continue;
    float sx = (vp.m[0] * wx + vp.m[4] * wy + vp.m[8] * wz + vp.m[12]) / w * 0.5f + 0.5f;
    float sy = (vp.m[1] * wx + vp.m[5] * wy + vp.m[9] * wz + vp.m[13]) / w * 0.5f + 0.5f;
    float left = std::round(sx * width - p.foot_x * scale) + p.x * scale;
    float up = std::round(sy * height + p.foot_y * scale) - p.y * scale;
    a.nx = b.nx = left / width * 2 - 1, c.nx = d.nx = (left + p.size * scale) / width * 2 - 1;
    a.ny = d.ny = up / height * 2 - 1, b.ny = c.ny = (up - p.size * scale) / height * 2 - 1;
    // Its depth runs evenly along the figure, so that small and large pieces agree about it.
    // Who jumps down passes in front of the wall, as close to the camera as where he lands.
    float front = p.in_air ? std::max(near[i], jump_front_) : p.cover_y != 0 ? p.cover_y + ground(p, p.base_y) : near[i];
    Spot lintel{};
    float wall = 0;
    const int owner = p.figure >= 0 ? p.figure / 32 % 8 : -1;
    const bool walks = !p.in_air && !p.lies && !p.glows && (owner == kHd2dOwner_Link || owner == kHd2dOwner_Follower || owner == kHd2dOwner_Sprite);
    const bool in_log = walks && terrain_.LogOver(p.foot_x, p.base_y, &lintel);
    if (in_log && owner == kHd2dOwner_Link) in_log_ = true;
    const bool in_door = in_log || (walks && terrain_.LintelAt(s, p.foot_x, p.base_y, &lintel, &wall));
    if (in_door && wall > 0) front = std::max(front, wall);
    if (p.glows) {  // on the face of a cliff it burns before the rock
      const float at = front;
      for (int up = 0; up <= 64; up += 4)
        for (int side = -8; side <= 8; side += 8) front = std::max(front, std::min(p.foot_y - up + terrain_.GroundAt(p.foot_x + side, p.foot_y - up) + 3, at + 40));
    }
    const float cz = z + front - near[i];
    auto depth = [&](float y, float back) {
      const float cy = (front - y) * kStretch + ground(p, p.base_y) * (g_stretch - kStretch), bz = cz - back;
      return (vp.m[2] * wx + vp.m[6] * cy + vp.m[10] * bz + vp.m[14]) / (vp.m[3] * wx + vp.m[7] * cy + vp.m[11] * bz + vp.m[15]);
    };
    // Bridges are lower than most heads. Who walks below one leans back in depth, so that it hides all of him.
    const float upright = p.below && terrain_.UnderBridge(p.foot_x, p.foot_y) ? 0.4f : 1;
    const float low = depth(p.foot_y, 0), slope = (depth(p.foot_y - 32 * upright * InTheAir(), 32 * (1 - upright)) - low) / 32;
    a.nz = d.nz = low + (p.foot_y - p.y) * slope, b.nz = c.nz = low + (p.foot_y - p.y - p.size) * slope;
    // The hedges of the maze are lower than he is. Under them all of him lies right below their upper side, as in the original.
    const float hedge = walks ? terrain_.HedgeOver(p.foot_x, p.base_y) : Terrain::kNothing;
    if (hedge != Terrain::kNothing) {
      auto beneath = [&](float ny) {  // where the ray through this line of the picture meets that plane
        const float h = hedge * kStretch, up = vp.m[1] * wx + vp.m[5] * h + vp.m[13], far = vp.m[3] * wx + vp.m[7] * h + vp.m[15];
        const float at = (ny * far - up) / (vp.m[9] - ny * vp.m[11]);
        return (vp.m[2] * wx + vp.m[6] * h + vp.m[10] * at + vp.m[14]) / (far + vp.m[11] * at);
      };
      const float order = (127 - p.order) * 0.000002f;
      a.nz = d.nz = beneath(a.ny) - order, b.nz = c.nz = beneath(b.ny) - order;
      for (Vertex *q : { &a, &b, &c, &d }) q->y = std::min(q->y, hedge);  // or his shadow would fall on top of it
    }
    // In a hollow log his head, which stands up straight here, must not come out through the bark: from the feet on he leans back below it.
    if (walks && terrain_.InLog(p.foot_x, p.base_y)) {
      const float h = (terrain_.GroundAt(p.foot_x, p.base_y) + 17) * kStretch, tall = 34, up_y = a.ny + (tall - (p.foot_y - p.y)) * (a.ny - b.ny) / p.size;
      const float up = vp.m[1] * wx + vp.m[5] * h + vp.m[13], far = vp.m[3] * wx + vp.m[7] * h + vp.m[15], at = (up_y * far - up) / (vp.m[9] - up_y * vp.m[11]);
      const float lean = std::max(((vp.m[2] * wx + vp.m[6] * h + vp.m[10] * at + vp.m[14]) / (far + vp.m[11] * at) - low) / tall, slope);
      a.nz = d.nz = low + (p.foot_y - p.y) * lean, b.nz = c.nz = low + (p.foot_y - p.y - p.size) * lean;
    }
    if (walks && terrain_.InLog(p.foot_x, p.base_y))  // his shadow must not come out through the bark
      for (Vertex *q : { &a, &b, &c, &d }) q->y = std::min(q->y, fg + 8);
    // Who goes through a door disappears in its opening: beyond a line on the wall nothing of him is left.
    float edge = 0;
    Terrain::Way way = p.in_air || (p.below && terrain_.LowerAt(p.foot_x, p.base_y) != Terrain::kNothing) ? Terrain::kNoDoor : terrain_.DoorAt(p.foot_x, p.base_y, &edge);
    if (way == Terrain::kNoDoor && !p.in_air && p.figure >= 0 && p.figure / 32 % 8 == kHd2dOwner_Follower && std::fabs(p.foot_x - s.focus_x) < 12) {  // whoever comes after Link is in the same door
      const Terrain::Way his = terrain_.DoorAt(s.focus_x, s.focus_y, &edge);
      if ((his == Terrain::kNorth && p.base_y < s.focus_y) || (his == Terrain::kSouth && p.base_y > s.focus_y)) way = his;
    }
    const bool below = in_door && (way == Terrain::kNoDoor || way == Terrain::kNorth);
    if (below) way = Terrain::kNorth;
    if (way != Terrain::kNoDoor && (below || way != Terrain::kNorth || p.base_y < edge - 3)) {
      auto seen = [&](float x, float h, float pz) {
        const float pw = vp.m[3] * x + vp.m[7] * h + vp.m[11] * pz + vp.m[15];
        return std::pair<float, float>((vp.m[0] * x + vp.m[4] * h + vp.m[8] * pz + vp.m[12]) / pw, (vp.m[1] * x + vp.m[5] * h + vp.m[9] * pz + vp.m[13]) / pw);
      };
      const bool across = way == Terrain::kWest || way == Terrain::kEast;
      const int side = way == Terrain::kWest ? 1 : -1;
      std::pair<float, float> from, to;
      if (across) {
        float g = terrain_.GroundAt(edge + side * 4, p.base_y - 6), h = Up(g, kSideDoor), x = edge - side * kSideDoor * 0.4f;
        // Up from a lower floor the frame is painted on the slope, 16 pixels out: one disappears only below it there.
        const float frame = terrain_.GroundAt(edge - side * kSideDoor, p.base_y - 6);
        if (frame > g + 4) x = edge - side * kSideDoor, g = frame, h = frame * g_stretch;
        from = seen(x, h, p.base_y - 30 + g), to = seen(x, h, p.base_y + 18 + g);
      } else if (below) {
        from = seen(p.foot_x, lintel.y * kStretch, lintel.z);
      } else if (way == Terrain::kNorth) {
        const float g = terrain_.GroundAt(p.foot_x, edge + 4);
        from = seen(p.foot_x, g * g_stretch + kDoorTop, edge + g + kDoorFront);
      } else {
        const float g = terrain_.GroundAt(p.foot_x, edge - 4);
        from = seen(p.foot_x, g * g_stretch, edge + kSouthDoor + g);
      }
      auto within = [&](const Vertex &q) {  // how far it is on the side of the room
        if (!across) return way == Terrain::kNorth ? from.second - q.ny : q.ny - from.second;
        return side * (q.nx - from.first - (to.first - from.first) * (q.ny - from.second) / (to.second - from.second));
      };
      const Vertex quad[4] = { a, b, c, d };
      std::vector<Vertex> left;
      for (int k = 0; k < 4; k++) {
        const Vertex &q = quad[k], &next = quad[(k + 1) & 3];
        const float i0 = within(q), i1 = within(next);
        if (i0 >= 0) left.push_back(q);
        if ((i0 >= 0) == (i1 >= 0)) continue;
        const float t = i0 / (i0 - i1);
        Vertex cut = q;
        for (float Vertex::*f : { &Vertex::x, &Vertex::y, &Vertex::z, &Vertex::u, &Vertex::v, &Vertex::nx, &Vertex::ny, &Vertex::nz, &Vertex::lean }) cut.*f += (next.*f - q.*f) * t;
        left.push_back(cut);
      }
      for (size_t k = 2; k < left.size(); k++) to_list.insert(to_list.end(), { left[0], left[k - 1], left[k] });
      if (left.size() > 2 && !caped) mine(p, ((int)left.size() - 2) * 3);
      continue;
    }
    if (p.shade > 0) {
      a.lean = b.lean = c.lean = d.lean = p.shade;
      shades.insert(shades.end(), { a, b, c, a, c, d });
      continue;
    }
    if (p.ghost) { ghosts.insert(ghosts.end(), { a, b, c, a, c, d }); continue; }
    to_list.insert(to_list.end(), { a, b, c, a, c, d });
    if (!caped) mine(p);
  }
  for (int i = 0; i < s.num_stones; i++) {
    Hd2dStone t = s.stones[i];
    t.height *= InTheAir();
    if (t.ball) {
      const float kRadius = 15, g = terrain_.GroundAt(t.x, t.y);
      Vec3 c{ t.x, Up(g, t.height) + kRadius, t.y + g };
      // Against a wall it comes towards the camera until nothing of the rock is inside of it.
      // In the picture it stays where it is.
      std::vector<Vec3> rock;
      for (float dy = -48; dy <= 48; dy += 4) {
        for (float dx = -16; dx <= 16; dx += 4) {
          const float h = terrain_.GroundAt(t.x + dx, t.y + dy);
          rock.push_back({ t.x + dx, h * g_stretch, t.y + dy + h });
        }
      }
      auto inside = [&] {
        for (const Vec3 &r : rock)
          if (Dot(r - c, r - c) < (kRadius - 1) * (kRadius - 1)) return true;
        return false;
      };
      for (int n = 0; n < 48 && inside(); n++) c = c + Vec3{ 0, std::sin(g_pitch), std::cos(g_pitch) };
      AppendBall(v, c.x, g + (c.y - g * g_stretch) / kStretch, c.z, kRadius, kStretch, g_pitch, (float)(i % 8 * 32), (float)(stones_y + i / 8 * 32), kMatLoose);
      continue;
    }
    if (t.bumper) {
      const float g = terrain_.GroundAt(t.x + 16, t.y + 16);
      const int ox = i % 8 * 32, oy = stones_y + i / 8 * 32;
      AppendBumper(v, t.x + 16, t.y + 16 + g, g, (float)ox, (float)oy, px + oy * tw + ox, tw, kMatLoose);
      continue;
    }
    if (t.spikes) {
      const float g = terrain_.GroundAt(t.x + 8, t.y + 8);
      AppendSpikes(v, t.x, t.y + g, g, (float)(i % 8 * 32), (float)(stones_y + i / 8 * 32), kMatLoose);
      continue;
    }
    if (t.mantle) {
      const float g = terrain_.GroundAt(t.x + 24, t.y + 36);
      AppendMantle(v, t.x, t.y + 32 + g, g, 0, (float)crown_top, kMatLoose);
      continue;
    }
    if (t.altar) {
      const float g = terrain_.GroundAt(t.x + 16, t.y + 36);
      AppendAltar(v, t.x, t.y + 32 + g, g, (float)(i % 8 * 32), (float)(stones_y + i / 8 * 32), kMatLoose);
      continue;
    }
    if (t.block) {
      const float g = terrain_.GroundAt(t.x + 8, t.y + 8);
      AppendBlock(v, t.x, t.y + g, g, (float)(i % 8 * 32), (float)(stones_y + i / 8 * 32), kMatLoose);
      continue;
    }
    if (t.head && s.dark_world) continue;  // the water flowers of the swamp, which are in the drawing as well
    if (t.head) {
      const int ox = i % 8 * 32, oy = stones_y + i / 8 * 32;
      HeadShape head{ 32, 32, 0, 32, 25, t.x, t.y, terrain_.GroundAt(t.x + 16, t.y + 28), (float)ox, (float)oy, kMatLoose, std::vector<uint8_t>(32 * 32), {}, std::vector<uint8_t>(32 * 32) };
      for (int k = 0; k < 32 * 32; k++) {
        const uint32_t c = px[(oy + k / 32) * tw + ox + k % 32];
        head.in[k] = c != 0, head.line[k] = (c & 255) + (c >> 8 & 255) + (c >> 16 & 255) < 150;
      }
      AppendHead(v, head);
      continue;
    }
    float g = terrain_.GroundAt(t.x, t.y) + t.height;
    size_t first = v.size();
    // A map drawing moves south with its height, a stone in the air is right above its ground.
    const float tu = (float)(i % 8 * 32), tv = (float)(stones_y + i / 8 * 32);
    if (t.pot) {
      AppendPot(v, t.x - 8, t.y + g - t.height - 9.36f, g, tu, tv, 1.7f, t.neck, kMatLoose);
    } else if (t.sign) {
      AppendSign(v, t.x - 8, t.y + g - t.height, g, tu, tv, kMatLoose);
      const float lean = CardLean(), len = std::sqrt(1 + lean * lean);  // what the shader does with things on the ground
      for (size_t k = first; k < v.size(); k++) v[k].y += v[k].lean * (1.12f / len - 1), v[k].z -= v[k].lean * kStretch * lean * 1.12f / len;
    } else if (t.bush)
      AppendBush(v, t.x, t.y + g - t.height, g, (float)(i % 8 * 32), (float)(stones_y + i / 8 * 32), kMatLoose);
    else AppendStone(v, t.size, t.x - t.size * 4, t.y - t.height - t.size * 4, (float)(i % 8 * 32), (float)(stones_y + i / 8 * 32), kMatLoose, g,
                [g](float, float) { return g; });
    // Figures are not seen in perspective. What Link holds has to stay right above him, not beside him.
    auto clip = [&](int row, float y) { return vp.m[row] * t.x + vp.m[row + 4] * Up(g, y - g) + vp.m[row + 8] * (t.y + g - t.height) + vp.m[row + 12]; };
    const float shift = (clip(0, g - t.height) / clip(3, g - t.height) * clip(3, g) - clip(0, g)) / vp.m[0];
    for (size_t k = first; k < v.size(); k++) v[k].x += shift, v[k].lean = -1 - t.cover;
  }
  crown_first_ = (int)v.size();
  if (s.crown.on) {
    int top = 64, bottom = 0;
    for (int k = 0; k < 64 * 64; k++)
      if (px[(crown_top + k / 64) * tw + k % 64]) top = std::min(top, k / 64), bottom = k / 64 + 1;
    const float g = std::max(terrain_.GroundAt(s.crown.x, s.crown.y), terrain_.GroundAt(s.crown.x, s.crown.y + 20));
    if (bottom > top) AppendCrown(v, s.crown.x, s.crown.y + g, g + s.crown.up * 1.09f * InTheAir(), 32, (float)(crown_top + top), (float)(bottom - top), kMatCrown);
  }
  crown_count_ = (int)v.size() - crown_first_;
  glBindTexture(GL_TEXTURE_2D, sprite_tex_);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, tw, th, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
  glBindBuffer(GL_ARRAY_BUFFER, spr_vbo_);
  shades_ = (int)shades.size(), ghosts.insert(ghosts.end(), shades.begin(), shades.end());
  const int ghost_count = (int)ghosts.size();
  v.insert(v.end(), ghosts.begin(), ghosts.end());
  if (!cloak.empty()) link_first_.push_back((GLint)v.size()), link_count_.push_back((GLsizei)cloak.size());
  v.insert(v.end(), cloak.begin(), cloak.end()), cloak_count_ = (int)cloak.size();
  if (g_stretch != kStretch)  // what is loose keeps its own height, on the floor below it
    terrain_.KeepShape(v.data(), v.size());
  glBufferData(GL_ARRAY_BUFFER, v.size() * sizeof(Vertex), v.data(), GL_STREAM_DRAW);
  spr_count_ = (int)v.size(), ghosts_ = ghost_count;
}

// The time as one more counter, with the digits of the game: a sun or a moon above hours and minutes. px: 256 x 72 pixels, the
// rows are those of the layer with the counters. Returns whether there is one, false where these are not shown.
bool Renderer::DrawClock(const Hd2dScene &s, uint32_t *px) {
  memset(px, 0, 256 * 72 * 4);
  if (!g_hd2d_prefs.clock) return false;
  for (int i = 8; i < 11; i++) {  // the rupees are always there
    const int tile = s.vram[(s.hud_map_addr + 3 * 32 + i) & 0x7fff] & 0x3ff;
    if (tile < 0x90 || tile > 0x99) return false;
  }
  int hour, minute;
  if (g_hd2d_prefs.clock == 2) {
    const time_t now = time(nullptr);
    const tm *t = localtime(&now);
    if (!t) return false;
    hour = t->tm_hour, minute = t->tm_min;
  } else {
    if (!ClockOn() || s.story_night) return false;
    const int m = (int)(Hd2d_Hour() * 60) % 1440;
    hour = m / 60, minute = m % 60;
  }
  static const char *const kSun[8] = { "...##...", ".#.oo.#.", "..oooo..", "#oowooo#", "#oooooo#", "..oooo..", ".#.oo.#.", "...##..." };
  static const char *const kMoon[8] = { "..ooo...", ".ooo....", "ooo.....", "ooo.....", "ooo....o", "oooo..oo", ".oooooo.", "..oooo.." };
  const bool sun = hour >= 6 && hour < 18;
  auto ink = [](uint32_t r, uint32_t g, uint32_t b) { return 0xff000000u | b << 16 | g << 8 | r; };
  const uint32_t black = ink(0, 0, 0);
  auto dot = [&](int x, int y, uint32_t c) { if (x >= 0 && x < 40 && y >= 0 && y < 72) px[y * 256 + x] = c; };
  for (int pass = 0; pass < 2; pass++)  // first the dark rim
    for (int y = 0; y < 8; y++)
      for (int x = 0; x < 8; x++) {
        const char c = (sun ? kSun : kMoon)[y][x];
        if (c == '.') continue;
        if (pass) dot(15 + x, 16 + y, c == 'w' ? ink(255, 255, 224) : c == '#' ? ink(248, 160, 32) : sun ? ink(255, 216, 64) : ink(208, 224, 255));
        else dot(14 + x, 16 + y, black), dot(16 + x, 16 + y, black), dot(15 + x, 15 + y, black), dot(15 + x, 17 + y, black);
      }
  const int digits[4] = { hour / 10, hour % 10, minute / 10, minute % 10 };
  for (int i = 0; i < 4; i++)
    for (int y = 0; y < 8; y++) {
      const uint16_t bits = s.vram[(s.hud_tile_addr + (0x90 + digits[i]) * 8 + y) & 0x7fff];
      for (int x = 0; x < 8; x++) {
        const int c = (bits >> (7 - x) & 1) | (bits >> (15 - x) & 1) << 1;
        if (c) dot(1 + i * 8 + (i > 1 ? 5 : 0) + x, 24 + y, Rgba(s.cgram[4 + c]));
      }
    }
  for (int y : { 26, 29 }) {
    const int x = y == 26 ? 19 : 18;  // leaning like the digits
    for (int j = -1; j < 3; j++) for (int i = -1; i < 3; i++) if ((i >= 0 && i < 2) || (j >= 0 && j < 2)) if (px[(y + j) * 256 + x + i] == 0) dot(x + i, y + j, black);
    for (int j = 0; j < 2; j++) for (int i = 0; i < 2; i++) dot(x + i, y + j, ink(248, 248, 248));
  }
  return true;
}

void Renderer::UploadHud(const Hd2dScene &s) {
  static uint32_t px[256 * 312];
  for (int y = 0; y < 224; y++) {
    int my = y + 1 + s.hud_y;
    for (int x = 0; x < 256; x++) {
      int mx = x + s.hud_x;
      int map = s.hud_map_addr + ((my >> 3 & 31) << 5) + (mx >> 3 & 31);
      if ((mx & 0x100) && s.hud_wide) map += 0x400;
      if ((my & 0x100) && s.hud_high) map += s.hud_wide ? 0x800 : 0x400;
      uint16_t t = s.vram[map & 0x7fff];
      int row = t & 0x8000 ? 7 - (my & 7) : my & 7, k = t & 0x4000 ? mx & 7 : 7 - (mx & 7);
      uint16_t bits = s.vram[(s.hud_tile_addr + (t & 0x3ff) * 8 + row) & 0x7fff];
      int c = (bits >> k & 1) | (bits >> (k + 8) & 1) << 1;
      px[y * 256 + x] = c ? Rgba(s.cgram[(t >> 10 & 7) * 4 + c]) : 0;
    }
  }
  if (Hd2dSettings_Open()) memset(px, 0, 256 * 224 * 4);
  Hd2d_DrawNotice(px, 256, 224, 0);
  memset(px + 256 * 224, 0, 256 * 16 * 4);
  Hd2d_DrawFps(px, 256, 0, 225, 0);
  clock_on_ = DrawClock(s, px + 256 * 240);
  glBindTexture(GL_TEXTURE_2D, hud_tex_);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 256, 312, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
}

// 512 x 512 pixels that repeat. Drawn again only when its tiles or colours change.
void Renderer::UploadCover(const Hd2dScene &s) {
  static std::vector<uint16_t> now;
  now.clear();
  for (int y = 0; y < 64; y++)
    for (int x = 0; x < 64; x++) {
      int map = s.cover_map_addr + ((y & 31) << 5) + (x & 31);
      if (x >= 32 && s.cover_wide) map += 0x400;
      if (y >= 32 && s.cover_high) map += s.cover_wide ? 0x800 : 0x400;
      now.push_back(s.vram[map & 0x7fff]);
    }
  bool used[1024] = {};
  for (int i = 0; i < 64 * 64; i++) used[now[i] & 0x3ff] = true;
  for (int i = 0; i < 1024; i++)
    for (int k = 0; k < 16 && used[i]; k++) now.push_back(s.vram[(s.cover_tile_addr + i * 16 + k) & 0x7fff]);
  now.insert(now.end(), s.cgram, s.cgram + 128);
  now.insert(now.end(), s.cover_water, s.cover_water + 1024);
  const int left = s.bg1_x, top = s.bg1_y;
  if (s.cover_cut) {
    now.push_back(left), now.push_back(top);
    for (int i = 0; i < 224; i++) now.push_back(s.cover_from_x[i] | s.cover_to_x[i] << 8);
  }
  if (now == cover_from_) return;
  cover_from_ = now;
  std::vector<uint32_t> px(512 * 512, 0);
  for (int i = 0; i < 512 * 512; i++) {
    const int x = i & 511, y = i >> 9, t = now[(y >> 3) * 64 + (x >> 3)], row = t & 0x8000 ? 7 - (y & 7) : y & 7, k = t & 0x4000 ? x & 7 : 7 - (x & 7);
    const int at = s.cover_tile_addr + (t & 0x3ff) * 16 + row, low = s.vram[at & 0x7fff] >> k, high = s.vram[(at + 8) & 0x7fff] >> k;
    const int c = (low & 1) | (low >> 8 & 1) << 1 | (high & 1) << 2 | (high >> 8 & 1) << 3;
    if (s.cover_cut) {  // what is above or below the 2D picture is like its border
      const int line = std::min(std::max(((y - top + 128) & 511) - 128, 0), 223), column = ((x - left + 128) & 511) - 128;
      if (column < s.cover_from_x[line] || column > s.cover_to_x[line]) continue;
    }
    if (c) px[i] = Rgba(s.cgram[(t >> 10 & 7) * 16 + c]);
    if (c && s.cover_water[t & 0x3ff]) px[i] = (px[i] & 0xffffff) | 0xc0000000;  // the shader knows water by its alpha
  }
  cover_px_ = px;
  if (!cover_tex_) cover_tex_ = MakeTexture(GL_NEAREST);
  glBindTexture(GL_TEXTURE_2D, cover_tex_);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 512, 512, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
}

void Renderer::DrawSprites(bool scene) {
  glBindVertexArray(spr_vao_);
  int from = 0;
  for (size_t i = 0; i < link_first_.size() && scene && warp_; i++) {  // Link comes later, see DrawWarp
    if (link_first_[i] > from) glDrawArrays(GL_TRIANGLES, from, link_first_[i] - from);
    from = link_first_[i] + link_count_[i];
  }
  const int plain = spr_count_ - ghosts_ - cloak_count_;
  if (plain > from) glDrawArrays(GL_TRIANGLES, from, plain - from);
}

void Renderer::GatherLamps(const Hd2dScene &s, float time, float dt) {
  struct Lamp { Hd2dLight l; float z, far; bool torch; bool bowl = false; float fire_z = 0; };
  std::vector<Lamp> all;
  num_lamps_ = 0, link_x_ = s.focus_x, link_z_ = s.focus_y;
  const bool room = terrain_.indoors();
  int torches = 0;
  if (effects_on_ && !s.nowhere && !s.warp) {
    for (int i = 0; i < s.num_lights; i++) all.push_back({ s.lights[i], 0, 0, false });
    if (Hd2d_Shows(kHd2dFx_Lamps)) for (const Terrain::Fire &f : terrain_.fires()) {
      const float ground = terrain_.GroundAt(f.x, f.z - f.high + 10), up = f.high - ground;
      if (f.kind == Terrain::kBurns) { all.push_back({ { f.x, f.z - ground, up, 112, 1.6f, 1.0f, 0.44f, true }, 0, 0, true, up < 13, f.z }); continue; }
      if (day_.evening <= 0) continue;
      const float e = day_.evening, high = std::max(f.high - terrain_.GroundAt(f.x, f.z - f.high + 14), 4.0f);
      if (f.kind == Terrain::kLampLight) all.push_back({ { f.x, f.z - f.high + 14, high, 118, 1.5f * e, 1.05f * e, 0.55f * e, true }, 0, 0, true });
      else all.push_back({ { f.x, f.z - f.high + 14, high, f.kind == Terrain::kDoorLight ? 84.0f : 64.0f, 1.25f * e, 0.80f * e, 0.38f * e, false }, 0, 0, true });
    }
  }
  for (Lamp &a : all) {
    a.far = std::hypot(a.l.x - s.focus_x, (a.l.y - s.focus_y) * 1.2f);  // the camera follows him
    if (a.torch && a.far < 300) torches++;
    if (!a.torch) a.far -= 120;  // what moves counts more
  }
  std::sort(all.begin(), all.end(), [](const Lamp &a, const Lamp &b) { return a.far < b.far; });
  const float dim = torches && room && !s.dark ? 1.0f : 0;
  torchlight_ = getenv("INSTANT") ? dim : torchlight_ < dim ? std::min(torchlight_ + std::min(dt, 0.05f) * 2, dim) : std::max(torchlight_ - std::min(dt, 0.05f) * 2, dim);
  bool changed = !lamp_tex_;
  for (const Lamp &a : all) {
    if (num_lamps_ == kLamps || a.far > 380) break;
    const int i = num_lamps_++;
    // Each fire flickers in its own time. It also moves a little, and with it the shadows.
    const float own = a.torch ? a.l.x * 0.37f + a.l.y * 0.23f : i * 1.9f, t = std::fmod(time, 1000.0f);
    float power = a.l.flickers ? 0.92f + 0.05f * std::sin(t * 11 + own) + 0.05f * std::sin(t * 17.3f + own * 2) + 0.03f * std::sin(t * 5.1f + own * 3) : 1;
    const float way = a.l.flickers ? 1.3f : 0, much = room ? 1.0f : 0.75f, g = terrain_.GroundAt(a.l.x, a.l.y, a.l.below);
    lamp_[i][0] = a.l.x + way * std::sin(t * 7 + own), lamp_[i][1] = g + a.l.height, lamp_[i][2] = a.l.y + g + way * std::sin(t * 9.1f + own * 2), lamp_[i][3] = a.l.reach * (0.96f + 0.04f * power);
    lamp_colour_[i][0] = std::pow(a.l.r, 1.6f) * power * much, lamp_colour_[i][1] = std::pow(a.l.g, 1.6f) * power * much, lamp_colour_[i][2] = std::pow(a.l.b, 1.6f) * power * much;
    const int cx = (int)std::floor((a.l.x - s.x0) / 8), cy = (int)std::floor((a.l.y - s.y0) / 8);
    lamp_at_[i][0] = (float)(s.x0 + (cx - Terrain::kSeen / 2) * 8), lamp_at_[i][1] = (float)(s.y0 + (cy - Terrain::kSeen / 2) * 8);
    if (!room || (lamp_cell_[i][0] == cx && lamp_cell_[i][1] == cy && lamp_cell_[i][2] == (int)terrain_version_)) continue;
    lamp_cell_[i][0] = cx, lamp_cell_[i][1] = cy, lamp_cell_[i][2] = (int)terrain_version_, changed = true;
    terrain_.SeenFrom(a.l.x, a.l.y, lamp_seen_[i]);
  }
  if (!changed) return;
  if (!lamp_tex_) lamp_tex_ = MakeTexture(GL_LINEAR);
  static uint8_t wide[320 * 32];
  for (int i = 0; i < kLamps; i++)
    for (int y = 0; y < 32; y++) memcpy(wide + y * 320 + i * 32, lamp_seen_[i] + y * 32, 32);
  glBindTexture(GL_TEXTURE_2D, lamp_tex_), glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, 320, 32, 0, GL_RED, GL_UNSIGNED_BYTE, wide);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
}

void Renderer::SetLamps(const Shader &sh) {
  sh.Set("uLamps", num_lamps_), sh.Set("uCasts", num_casts_), sh.Set("uLampRoom", terrain_.indoors() ? 1.0f : 0.0f), sh.Set("uCastTop", casts_top_);
  sh.Set4("uLamp", lamp_[0], num_lamps_), sh.Set3("uLampColour", lamp_colour_[0], num_lamps_), sh.Set2("uLampAt", lamp_at_[0], num_lamps_), sh.Set4("uCast", cast_[0], num_casts_);
  int near_it[kLamps] = {};
  for (int i = 0; i < num_lamps_; i++)
    for (int k = 0; k < num_casts_; k++)
      if (std::hypot(cast_[k][0] - lamp_[i][0], cast_[k][2] - lamp_[i][2]) < lamp_[i][3]) near_it[i] |= 1 << k;
  sh.Set1("uLampCasts", near_it, num_lamps_);
  sh.Set("uDots", num_dots_), sh.Set4("uDot", dot_[0], num_dots_);
  // What shines by itself in the evening, the closest ones.
  float pane[12][4];
  int panes = 0;
  std::vector<std::pair<float, const Terrain::Fire *>> close;
  if (!terrain_.indoors() && day_.evening > 0 && Hd2d_Shows(kHd2dFx_Lamps))
    for (const Terrain::Fire &f : terrain_.fires()) if (f.kind != Terrain::kBurns) close.push_back({ std::hypot(f.x - link_x_, f.z - link_z_), &f });
  std::sort(close.begin(), close.end());
  for (const auto &c : close) {
    if (panes == 12) break;
    pane[panes][0] = c.second->x, pane[panes][1] = c.second->high, pane[panes][2] = c.second->z, pane[panes++][3] = (float)c.second->kind;
  }
  sh.Set("uPanes", panes), sh.Set4("uPane", pane[0], panes), sh.Set("uEvening", day_.evening);
  const float day[4] = { day_.tint[0], day_.tint[1], day_.tint[2], day_.colour };
  sh.Set("uDay", day);
  sh.Set("uAmbient", Vec3{ 1 - 0.34f * torchlight_, 1 - 0.32f * torchlight_, 1 - 0.24f * torchlight_ });
  sh.Set("uLampSeen", 4), BindTex(4, lamp_tex_), glActiveTexture(GL_TEXTURE0);
  SetKeys(sh);
  int near_key[kHd2dKeys] = {};
  for (int i = 0; i < kHd2dKeys; i++)
    for (int k = 0; k < num_casts_; k++)
      if (std::hypot(cast_[k][0] - key_at_[i][0], cast_[k][2] - key_at_[i][2]) < 130) near_key[i] |= 1 << k;
  sh.Set1("uKeyCasts", near_key, kHd2dKeys);
  float ring[4][4] = {}, hot[12][4], tone[4][3] = {};
  for (size_t i = 0; i < rings_.size() && i < 4; i++) {
    const Ring &r = rings_[rings_.size() - 1 - i];
    ring[i][0] = r.x, ring[i][1] = r.z, ring[i][2] = r.speed * r.old, ring[i][3] = r.power * std::pow(1 - r.old / 1.2f, 1.5f);
    tone[i][0] = r.colour.x, tone[i][1] = r.colour.y, tone[i][2] = r.colour.z;
  }
  for (size_t i = 0; i < scorch_.size(); i++) hot[i][0] = scorch_[i].x, hot[i][1] = scorch_[i].z, hot[i][2] = scorch_[i].r, hot[i][3] = scorch_[i].frost ? -scorch_[i].heat : scorch_[i].heat;
  float burnt[4] = { 1e9f, 1e9f, -1e9f, -1e9f };
  for (const Scorch &c : scorch_) burnt[0] = std::min(burnt[0], c.x - c.r), burnt[1] = std::min(burnt[1], c.z - c.r), burnt[2] = std::max(burnt[2], c.x + c.r), burnt[3] = std::max(burnt[3], c.z + c.r);
  float ripple[12][4] = {};
  for (size_t i = 0; i < ripples_.size(); i++) {
    const Ripple &r = ripples_[i];
    ripple[i][0] = r.x, ripple[i][1] = r.y, ripple[i][2] = 3 + 21 * r.old, ripple[i][3] = r.power * std::min(r.old * 8, 1.0f) * std::pow(1 - r.old / 1.5f, 1.3f);
  }
  float track[kTracks][4] = {}, trod[4] = { 1e9f, 1e9f, -1e9f, -1e9f };
  for (size_t i = 0; i < tracks_.size(); i++) {
    const Track &t = tracks_[tracks_.size() - 1 - i];  // the newest lies on top
    track[i][0] = t.x, track[i][1] = t.y, track[i][2] = t.way, track[i][3] = std::min((1 - t.old / t.stay) * 1.6f, 0.99f) + (t.sand ? 2 : 0) + 4 * t.size;
    trod[0] = std::min(trod[0], t.x - 7), trod[1] = std::min(trod[1], t.y - 7), trod[2] = std::max(trod[2], t.x + 7), trod[3] = std::max(trod[3], t.y + 7);
  }
  float press[kPresses][4] = {};
  for (size_t i = 0; i < presses_.size(); i++) {
    const Press &p = presses_[i];
    const float t = std::max(p.old / kPressStay - 0.2f, 0.0f) / 0.8f;
    press[i][0] = p.x, press[i][1] = p.y, press[i][2] = p.way, press[i][3] = p.in * (1 - t * t * (3 - 2 * t));
  }
  sh.Set("uPresses", (int)presses_.size()), sh.Set4("uPress", press[0], (int)presses_.size());
  float thaw[kThaws][4] = {};
  for (size_t i = 0; i < thaws_.size(); i++) {
    const Thaw &t = thaws_[i];
    thaw[i][0] = t.x, thaw[i][1] = t.g, thaw[i][2] = t.y + t.g, thaw[i][3] = t.r + std::min(std::max(Left(t), 0.0f), 0.98f);
  }
  sh.Set("uThaws", season_.winter + season_.autumn > 0.01f ? (int)thaws_.size() : 0), sh.Set4("uThaw", thaw[0], std::max((int)thaws_.size(), 1));
  sh.Set("uTracks", (int)tracks_.size()), sh.Set4("uTrack", track[0], (int)tracks_.size()), sh.Set("uTrod", trod);
  sh.Set("uRipples", (int)ripples_.size()), sh.Set4("uRipple", ripple[0], (int)ripples_.size());
  sh.Set("uBurnt", burnt), sh.Set("uWaves", (int)std::min(rings_.size(), (size_t)4));
  sh.Set4("uWave", ring[0], 4), sh.Set("uScorches", (int)scorch_.size()), sh.Set4("uScorch", hot[0], (int)scorch_.size());
  sh.Set3("uWaveColour", tone[0], 4);
}

void Renderer::Spell(const Hd2dScene &s, float time, float dt) {
  const Hd2dSpell &spell = s.spell;
  const bool may = effects_on_ && !s.nowhere && !s.warp, on = may && spell.kind;
  if (on && spell.kind != spell_kind_) spell_kind_ = spell.kind, spell_phase_ = -1;
  const float dark = on ? spell.dark : 0;
  spell_dark_ = dark > spell_dark_ ? std::min(spell_dark_ + dt * 2.6f, dark) : std::max(spell_dark_ - dt * 0.9f, dark);
  keys_on_ = false;
  for (int i = 0; i < kHd2dKeys; i++) {
    Key &k = key_[i];
    const Hd2dKey &to = spell.keys[i];
    if (may && to.on) {
      const float g = terrain_.GroundAt(to.x, to.y);
      float high = g + to.height, top;
      if (terrain_.TopAt(to.x, to.y, &top)) high = std::max(high, top + 18);  // never inside of a house or tree
      const float way = to.jumps || !k.live ? 1 : 1 - std::exp(-dt * 8), grow = to.jumps ? 1 : 1 - std::exp(-dt * 14);
      k.x += (to.x - k.x) * way, k.y += (high - k.y) * way, k.z += (to.y + g - k.z) * way, k.reach += (to.reach - k.reach) * way;
      const float want[3] = { std::pow(to.r, 1.6f), std::pow(to.g, 1.6f), std::pow(to.b, 1.6f) };
      for (int c = 0; c < 3; c++) k.colour[c] += (want[c] - k.colour[c]) * grow;
      k.live = true;
    } else {
      for (float &c : k.colour) c *= std::exp(-dt * 4.5f);
      if (std::max(k.colour[0], k.colour[2]) < 0.02f) k.colour[0] = k.colour[1] = k.colour[2] = 0, k.live = false;
    }
    const float t = std::fmod(time, 1000.0f), power = 0.93f + 0.05f * std::sin(t * 13 + i * 2) + 0.05f * std::sin(t * 21.7f + i * 5);
    key_at_[i][0] = k.x + 1.5f * std::sin(t * 8 + i), key_at_[i][1] = k.y, key_at_[i][2] = k.z + 1.5f * std::sin(t * 9.7f + i * 2), key_at_[i][3] = k.reach;
    for (int c = 0; c < 3; c++) key_colour_[i][c] = k.colour[c] * power;
    keys_on_ = keys_on_ || k.live;
  }
  // What has just begun to burn or burst.
  auto ring = [&](float x, float y, float speed, float power) {
    rings_.push_back({ x, y + terrain_.GroundAt(x, y), 0, speed, power, spell_kind_ == kHd2dSpell_Fire ? Vec3{ 1.0f, 0.42f, 0.10f } : spell_kind_ == kHd2dSpell_Ice ? Vec3{ 0.35f, 0.65f, 1.0f } : Vec3{ 1.0f, 0.72f, 0.30f } });
  };
  const bool fire = spell_kind_ == kHd2dSpell_Fire, bursts = fire && spell.phase == 2;
  if (on && spell.phase != spell_phase_) {
    if (bursts || (spell_kind_ == kHd2dSpell_Ice && spell.phase == 1)) {
      ring(s.focus_x, s.focus_y, 330, fire ? 1.4f : 0.7f), effects_.Burst(terrain_, s.focus_x, s.focus_y, 14, 110, fire ? 0 : 2);
      if (fire) for (auto &f : fire_) f.on = false;
    }
    spell_phase_ = spell.phase;
  }
  if (!on) spell_phase_ = -1;
  fire_time_ += dt;
  const bool tick = fire_time_ > 0.05f;
  if (tick) fire_time_ = 0;
  for (int i = 0; i < kHd2dMaxFires; i++) {
    const auto &f = spell.fires[i];
    if (on && f.on && fire) {
      if (!fire_[i].on || fire_[i].x != f.x || fire_[i].y != f.y) {
        effects_.Burst(terrain_, f.x, f.y, 10, bursts ? 22 : 4, bursts ? 0 : 1);
        if (bursts && !(i & 3)) ring(f.x, f.y, 210, 0.45f);
        if (scorch_.size() == 12) scorch_.erase(scorch_.begin());
        scorch_.push_back({ f.x, f.y + terrain_.GroundAt(f.x, f.y), bursts ? 34.0f : 13.0f, bursts ? 1.0f : 0.8f });
      } else if (tick && ((i + (int)(time * 20)) & 3) == 0) effects_.Burst(terrain_, f.x, f.y, 14, 1, 1);
    } else if (on && f.on && tick && i % 2 == 0) effects_.Burst(terrain_, f.x, f.y, 16, 1, 2);
    fire_[i].on = on && f.on, fire_[i].x = f.x, fire_[i].y = f.y;
  }
  if (on && spell_kind_ == kHd2dSpell_Quake && tick) {
    static int beat;
    if (++beat % 9 == 0) ring(s.focus_x, s.focus_y, 260, 0.8f);
    for (int i = 0; i < 3; i++) if (key_[i].live) effects_.Burst(terrain_, key_[i].x, key_[i].z - terrain_.GroundAt(key_[i].x, key_[i].z), 2, 2, i ? 3 : 0);
  }
  Weapons(s, may && !spell.kind, tick);
  if (on || (may && s.pendants[0].power > 0)) grand_ = true;  // so many lights at once
  else if (!keys_on_ && scorch_.empty()) grand_ = false;
  bool blast = false;
  for (const Shot &w : shot_) blast = blast || w.kind == kHd2dShot_Bomb || w.kind == kHd2dShot_BigBomb;
  for (const Shot &w : foe_) blast = blast || w.kind == kHd2dFoe_Blast;
  float dazzled = 0;
  for (const Shot &w : shot_) dazzled = std::max(dazzled, w.kind == kHd2dShot_BigBomb ? 0.85f : w.kind == kHd2dShot_Bomb ? 0.60f : w.kind == kHd2dShot_Spin ? 0.30f : 0);
  for (const Shot &w : foe_) if (w.kind == kHd2dFoe_Blast) dazzled = std::max(dazzled, 0.5f);
  dazzled = std::max(dazzled, may ? 0.22f * s.weapons.charge * s.weapons.charge : 0);
  dazzled_ = dazzled > dazzled_ ? std::min(dazzled_ + dt * 7, dazzled) : std::max(dazzled_ - dt * 1.3f, dazzled);
  const float haze = on ? 1 : may && blast ? 0.7f : 0;
  haze_ = haze > haze_ ? haze : std::max(haze_ - dt * 1.4f, haze);
  for (Ring &r : rings_) r.old += dt;
  rings_.erase(std::remove_if(rings_.begin(), rings_.end(), [](const Ring &r) { return r.old > 1.2f; }), rings_.end());
  for (Scorch &c : scorch_) c.heat -= dt / 2.8f;
  scorch_.erase(std::remove_if(scorch_.begin(), scorch_.end(), [](const Scorch &c) { return c.heat <= 0; }), scorch_.end());
  // Next to the fire the night looks blue.
  static const float kNight[4][3] = { { 1, 1, 1 }, { 0.21f, 0.20f, 0.38f }, { 0.20f, 0.27f, 0.46f }, { 0.27f, 0.24f, 0.32f } };
  for (int c = 0; c < 3; c++) day_.tint[c] *= 1 + (kNight[spell_kind_][c] - 1) * spell_dark_;
  static const float kDazzled[3] = { 0.36f, 0.35f, 0.47f };
  for (int c = 0; c < 3; c++) day_.tint[c] *= 1 + (kDazzled[c] - 1) * dazzled_;
  day_.shadow *= 1 - 0.6f * dazzled_;
  day_.colour *= 1 - 0.25f * spell_dark_, day_.shadow *= 1 - 0.8f * spell_dark_;
}

// What the weapons throw off: glowing embers behind the fire, mist behind the ice, light behind the blade, and what flies
// when they hit something.
void Renderer::Weapons(const Hd2dScene &s, bool on, bool tick) {
  const Hd2dWeapons &w = s.weapons;
  auto linear = [](uint32_t c) { return Vec3{ std::pow((c >> 16 & 255) / 255.0f, 2.2f), std::pow((c >> 8 & 255) / 255.0f, 2.2f), std::pow((c & 255) / 255.0f, 2.2f) }; };
  const Vec3 blade = linear(w.colour), charged = linear(w.charged);
  const bool blue = w.charged != w.colour;
  auto ring = [&](float x, float y, float speed, float power, const Vec3 &c) { rings_.push_back({ x, y + terrain_.GroundAt(x, y), 0, speed, power, c }); };
  auto mark = [&](float x, float y, float r, float heat, bool frost) {
    if (scorch_.size() == 12) scorch_.erase(scorch_.begin());
    scorch_.push_back({ x, y + terrain_.GroundAt(x, y), r, heat, frost });
  };
  static const Vec3 kRed{ 1.0f, 0.10f, 0.06f }, kSilver{ 0.60f, 0.78f, 1.0f }, kMagic{ 0.25f, 0.42f, 1.0f };
  for (int k = 0; k < kHd2dShots; k++) {
    Shot &old = shot_[k];
    Shot now{ on ? w.shots[k].kind : 0, w.shots[k].x, w.shots[k].y, w.shots[k].z };
    const bool fresh = now.kind != old.kind;
    const float way = std::hypot(now.x - old.x, now.y - old.y);
    // It hits a wall that stands in front of the place where it was seen last. There the ground is free.
    const float hx = old.kind && fresh ? old.x : now.x, hy = old.kind && fresh ? old.y : now.y;
    switch (now.kind) {
    case kHd2dShot_Bomb: case kHd2dShot_BigBomb: {
      if (!fresh) break;
      const bool big = now.kind == kHd2dShot_BigBomb;
      effects_.Burst(terrain_, now.x, now.y, now.z + 2, big ? 130 : 44, 0, { 1, 1, 1 }, big ? 1.5f : 1);
      effects_.Burst(terrain_, now.x, now.y, 4, big ? 40 : 14, 3, { 1, 1, 1 }, big ? 1.4f : 1);
      effects_.Burst(terrain_, now.x, now.y, now.z + 4, big ? 44 : 16, 6, { 1, 1, 1 }, big ? 2.2f : 1);
      ring(now.x, now.y, big ? 330 : 200, big ? 1.3f : 0.7f, { 1.0f, 0.50f, 0.16f });
      if (now.z < 20) mark(now.x, now.y, big ? 52 : 27, 1, false);
      break;
    }
    case kHd2dShot_Fire:
      if (tick && !fresh && way > 0) effects_.Burst(terrain_, now.x, now.y, now.z, 3, 1, { 1, 1, 1 }, 0.35f);
      break;
    case kHd2dShot_FireHit:
      if (fresh) effects_.Burst(terrain_, hx, hy, 10, 26, 0, { 1, 1, 1 }, 0.8f), effects_.Burst(terrain_, hx, hy, 8, 5, 6, { 1, 1, 1 }, 0.5f), ring(hx, hy, 130, 0.35f, { 1.0f, 0.42f, 0.10f }), mark(hx, hy, 17, 0.9f, false);
      else if (tick) effects_.Burst(terrain_, now.x, now.y, 8, 2, 1);
      break;
    case kHd2dShot_Ice:
      if (tick && !fresh && way > 0) effects_.Burst(terrain_, now.x, now.y, now.z, 5, 7);
      break;
    case kHd2dShot_IceHit:
      if (fresh) effects_.Burst(terrain_, hx, hy, 10, 30, 2, { 1, 1, 1 }, 0.8f), effects_.Burst(terrain_, hx, hy, 6, 14, 7), ring(hx, hy, 130, 0.35f, { 0.35f, 0.65f, 1.0f }), mark(hx, hy, 24, 1, true);
      break;
    case kHd2dShot_Beam:
      if (!fresh && way > 0) effects_.Burst(terrain_, now.x, now.y, now.z, 1, 4, blade);
      break;
    case kHd2dShot_BeamHit:
      if (fresh) effects_.Burst(terrain_, now.x, now.y, 10, 18, 8, blade, 0.8f), ring(now.x, now.y, 130, 0.30f, blade);
      break;
    case kHd2dShot_Somaria:
      if (!fresh && way > 0) effects_.Burst(terrain_, now.x, now.y, now.z, 1, 4, kRed);
      break;
    case kHd2dShot_Bursts:
      if (fresh) effects_.Burst(terrain_, now.x, now.y, 8, 34, 8, kRed), ring(now.x, now.y, 150, 0.45f, kRed);
      break;
    case kHd2dShot_Clink:
      if (fresh) effects_.Burst(terrain_, now.x, now.y, 8, 9, 0, { 1, 1, 1 }, 0.55f);
      break;
    case kHd2dShot_ArrowHit:
      if (fresh && old.kind == kHd2dShot_Arrow) effects_.Burst(terrain_, now.x, now.y, 8, 5, 3, { 1, 1, 1 }, 0.5f);
      break;
    case kHd2dShot_SilverHit:
      if (fresh && old.kind == kHd2dShot_Silver) effects_.Burst(terrain_, now.x, now.y, 8, 20, 8, kSilver, 0.7f), ring(now.x, now.y, 130, 0.35f, kSilver);
      break;
    case kHd2dShot_Powder: {
      static const Vec3 kDust[3] = { { 0.55f, 1.0f, 0.35f }, { 1.0f, 0.80f, 0.30f }, { 1.0f, 0.45f, 0.75f } };
      if (fresh || tick) for (const Vec3 &c : kDust) effects_.Burst(terrain_, now.x, now.y, 8, fresh ? 14 : 2, 9, c);
      break;
    }
    case kHd2dShot_Hammer:
      if (fresh) effects_.Burst(terrain_, now.x, now.y, 2, 34, 10), effects_.Burst(terrain_, now.x, now.y, 3, 20, 3, { 1, 1, 1 }, 0.8f), ring(now.x, now.y, 140, 0.36f, { 1.0f, 0.90f, 0.70f });
      break;
    case kHd2dShot_Slash: case kHd2dShot_Byrna: {  // a thin arc from where the blade or the spark just was
      if (fresh || way <= 0) break;
      const bool slash = now.kind == kHd2dShot_Slash;
      const float mx = slash ? s.focus_x : w.mid_x, my = slash ? s.focus_y - 10 : w.mid_y;
      const float a = std::atan2(old.y - my, old.x - mx), ra = std::hypot(old.x - mx, old.y - my), rb = std::hypot(now.x - mx, now.y - my);
      float turn = std::atan2(now.y - my, now.x - mx) - a;
      turn -= 6.28318f * std::round(turn / 6.28318f);
      if (std::fabs(turn) > 2) break;
      const int steps = std::min(std::max((int)(std::fabs(turn) * rb / 1.8f), 1), 24);
      for (int i = 0; i < steps; i++) {
        const float t = (i + 1.0f) / steps, r = ra + (rb - ra) * t;
        for (int n = 0; n < 2 && slash; n++) {
          const float far = r - 1.5f - 3 * n;
          effects_.Trail(mx + far * std::cos(a + turn * t), s.focus_y, terrain_.FeetAt(s.focus_x, s.focus_y, s.focus_y, s.below), s.focus_y - (my + far * std::sin(a + turn * t)), blade, n ? 0.25f : 0.55f);
        }
        if (!slash) effects_.Burst(terrain_, mx + r * std::cos(a + turn * t), my + r * std::sin(a + turn * t), now.z, 1, 4, kMagic);
      }
      break;
    }
    case kHd2dShot_Spin: {  // the air swirls in the wake of the blade: a thin bright edge, inside it a veil that thins out
      if (fresh) { ring(w.mid_x, w.mid_y, 110, 0.40f, charged); break; }
      if (way <= 0) break;
      const float a = std::atan2(old.y - w.mid_y, old.x - w.mid_x);
      float turn = std::atan2(now.y - w.mid_y, now.x - w.mid_x) - a;
      turn -= 6.28318f * std::round(turn / 6.28318f);
      const int steps = std::max((int)(std::fabs(turn) * 24 / 1.5f), 1);
      const Vec3 deep{ blade.x * blade.x, blade.y * blade.y, blade.z };
      const Vec3 rim = (blade * 0.4f + Vec3{ 0.6f, 0.6f, 0.6f }) * 0.55f;
      // how far out, how strong, how long it stays: the inner ones are gone first, so the wake ends in a point
      static const float kVeil[5][3] = { { 24, 1.0f, 0.20f }, { 22, 0.30f, 0.17f }, { 20, 0.22f, 0.13f }, { 18, 0.15f, 0.10f }, { 16, 0.09f, 0.07f } };
      for (int i = 0; i < steps; i++) {
        const float at = a + turn * (i + 1) / steps, c = std::cos(at), sn = std::sin(at);
        for (int k = 0; k < 5; k++) effects_.Wake(terrain_, w.mid_x + kVeil[k][0] * c, w.mid_y + kVeil[k][0] * sn, now.z, (k ? deep : rim) * kVeil[k][1], kVeil[k][2]);
        // torn streaks of wind outside and inside of it
        if (std::sin(at * 3.0f) > 0.35f) effects_.Wake(terrain_, w.mid_x + 28 * c, w.mid_y + 28 * sn, now.z + 2, deep * 0.35f, 0.12f);
        if (std::sin(at * 4.0f + 2.0f) > 0.55f) effects_.Wake(terrain_, w.mid_x + 12 * c, w.mid_y + 12 * sn, now.z - 3, rim * 0.35f, 0.10f);
      }
      break;
    }
    }
    old = now;
  }
  // What enemies shoot leaves a trail and bursts where it ends. When a room changes all of it is gone at once, that is no hit.
  int gone = 0;
  for (int k = 0; k < 16; k++) gone += foe_[k].kind && !w.foes[k].kind;
  for (int k = 0; k < 16; k++) {
    Shot &old = foe_[k];
    const Shot now{ on ? w.foes[k].kind : 0, w.foes[k].x, w.foes[k].y, w.foes[k].z };
    const Vec3 own = linear(w.foes[k].colour);
    const float way = std::hypot(now.x - old.x, now.y - old.y);
    if (now.kind && now.kind == old.kind && way > 0 && way < 40) {
      if (now.kind == kHd2dFoe_Fire && tick) effects_.Burst(terrain_, now.x - 4, now.y - 6, now.z, 2, 1, { 1, 1, 1 }, 0.3f);
      if (now.kind == kHd2dFoe_Magic) effects_.Burst(terrain_, now.x - 4, now.y - 6, now.z, 1, 4, own);
    }
    if (now.kind == kHd2dFoe_Blast && old.kind != kHd2dFoe_Blast) {
      effects_.Burst(terrain_, now.x, now.y, now.z, 40, 0), effects_.Burst(terrain_, now.x, now.y, 4, 14, 3), effects_.Burst(terrain_, now.x, now.y, now.z, 14, 6);
      ring(now.x, now.y, 200, 0.7f, { 1.0f, 0.50f, 0.16f }), mark(now.x, now.y, 26, 1, false);
    }
    if (on && !now.kind && gone <= 3 && (old.kind == kHd2dFoe_Fire || old.kind == kHd2dFoe_Magic)) effects_.Burst(terrain_, old.x - 4, old.y - 6, old.z, 12, old.kind == kHd2dFoe_Fire ? 0 : 8, own, 0.6f);
    old = now;
  }
  for (int k = 0; k < 17; k++) {
    const auto &h = w.hits[k];
    if (on && h.count != hit_[k] && Hd2d_Shows(kHd2dFx_Sword)) effects_.Burst(terrain_, h.x, h.y, h.z, k == 16 ? 14 : 18, k == 16 ? 0 : 8, blade, k == 16 ? 0.7f : 0.8f);
    hit_[k] = h.count;
  }
  const float charge = on ? w.charge : 0;
  if (charge > 0 && tick) effects_.Burst(terrain_, w.x, w.y, w.z, charge < 1 ? 2 + (int)(3 * charge) : 2, 5, charged);
  if (charge >= 1 && charge_ < 1) effects_.Burst(terrain_, w.x, w.y, w.z, 16, 8, charged, 0.6f), ring(s.focus_x, s.focus_y, 100, 0.40f, charged);
  charge_ = charge;
}

// All that a light sees below it, in one very wide picture.
void Renderer::DrawKeyShadows() {
  if (!keys_on_) return;
  if (!key_fbo_) {
    glGenFramebuffers(1, &key_fbo_);
    glActiveTexture(GL_TEXTURE0 + 5), glBindTexture(GL_TEXTURE_2D_ARRAY, key_tex_);
    glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_DEPTH_COMPONENT24, kKeySize, kKeySize, kHd2dKeys, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
  }
  glBindFramebuffer(GL_FRAMEBUFFER, key_fbo_), glDrawBuffer(GL_NONE), glReadBuffer(GL_NONE), glViewport(0, 0, kKeySize, kKeySize);
  shadow_sh_->Use(), shadow_sh_->Set("uDotted", 1.0f);  // the figures have their own shadows, see unshaded()
  for (int i = 0; i < kHd2dKeys; i++) {
    if (!key_[i].live) continue;
    const float under = terrain_.GroundAt(key_at_[i][0], key_at_[i][2] - key_at_[i][1]);
    const Vec3 from{ key_at_[i][0], Up(under, key_at_[i][1] - under), key_at_[i][2] };
    key_mat_[i] = Mul(Perspective(12.0f, 1, 4, 900, 0, 0), LookAt(from, from + Vec3{ 0, -1, 0 }, { 0, 0, -1 }));
    glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, key_tex_, 0, i), glClear(GL_DEPTH_BUFFER_BIT);
    shadow_sh_->Set("uLight", key_mat_[i]);
    DrawGeometry(*shadow_sh_);
  }
}

void Renderer::SetKeys(const Shader &sh) {
  sh.Set("uKeyShadow", 5), glActiveTexture(GL_TEXTURE0 + 5), glBindTexture(GL_TEXTURE_2D_ARRAY, key_tex_), glActiveTexture(GL_TEXTURE0);
  sh.Set("uKeys", keys_on_ ? (int)kHd2dKeys : 0);
  if (!keys_on_) return;
  sh.Set4("uKey", key_at_[0], kHd2dKeys), sh.Set3("uKeyColour", key_colour_[0], kHd2dKeys);
  for (int i = 0; i < kHd2dKeys; i++) sh.Set(("uKeyMat[" + std::to_string(i) + "]").c_str(), key_mat_[i]);
}

static Mat4 Inverse(const Mat4 &a) {
  double m[4][8] = {};
  for (int r = 0; r < 4; r++) { for (int c = 0; c < 4; c++) m[r][c] = a.m[c * 4 + r]; m[r][4 + r] = 1; }
  for (int c = 0; c < 4; c++) {
    int best = c;
    for (int r = c + 1; r < 4; r++) if (std::fabs(m[r][c]) > std::fabs(m[best][c])) best = r;
    for (int k = 0; k < 8; k++) std::swap(m[c][k], m[best][k]);
    const double d = m[c][c];
    for (int k = 0; k < 8; k++) m[c][k] /= d;
    for (int r = 0; r < 4; r++) if (r != c) { const double f = m[r][c]; for (int k = 0; k < 8; k++) m[r][k] -= f * m[c][k]; }
  }
  Mat4 r;
  for (int i = 0; i < 16; i++) r.m[i] = (float)m[i % 4][4 + i / 4];
  return r;
}

// Blurred reflections in water and puddles, in pixels as large as those of the figures.
void Renderer::DrawMirror(const Mat4 &vp, const Vec3 &eye, const Vec3 &fwd, float time, int rw, int rh) {
  const int px = std::max((int)std::round(rh / (2 * kTanHalfFov * kDistance)), 1);
  const int w = (rw + px - 1) / px, h = (rh + px - 1) / px;
  mirror_.Resize(w, h, GL_RGBA16F), mirror_soft_.Resize(w, h, GL_RGBA16F);
  glDisable(GL_BLEND), glDisable(GL_DEPTH_TEST), glBindVertexArray(empty_vao_);
  mirror_sh_->Use(), mirror_sh_->Set("uStanding", Hd2dHeightMap() && terrain_.indoors() ? 1.0f : 0.0f), mirror_sh_->Set("uTex", 0), mirror_sh_->Set("uAux", 1), mirror_sh_->Set("uBack", Inverse(vp)), mirror_sh_->Set("uViewProj", vp);
  mirror_sh_->Set("uEye", eye), mirror_sh_->Set("uFwd", fwd), mirror_sh_->Set("uSize", (float)rw, (float)rh), mirror_sh_->Set("uPx", (float)px), mirror_sh_->Set("uTime", std::fmod(time, 1000.0f));
  BindTex(1, scene_aux_), BindTex(0, scene_color_), Pass(mirror_);
  mirror_soft_sh_->Use(), mirror_soft_sh_->Set("uTex", 0), mirror_soft_sh_->Set("uAux", 1), mirror_soft_sh_->Set("uPx", (float)px), BindTex(0, mirror_.tex), Pass(mirror_soft_);
  auto breath = [&](bool behind) {  // behind his head or before his face
    if (season_.winter < 0.02f || !effects_on_) return;
    const Shader &sh = *mirror_breath_sh_;
    sh.Use(), sh.Set("uAux", 1), sh.Set("uViewProj", vp), sh.Set("uBack", Inverse(vp)), sh.Set("uEye", eye), sh.Set("uFwd", fwd), sh.Set("uPixel", 2.0f * px / rw, 2.0f * px / rh);
    sh.Set("uSize", (float)rw, (float)rh), sh.Set("uPx", (float)px), sh.Set("uStretch", kStretch), sh.Set("uTint", Vec3{ std::pow(day_.tint[0], 2.2f), std::pow(day_.tint[1], 2.2f), std::pow(day_.tint[2], 2.2f) });
    BindTex(1, scene_aux_), glBindVertexArray(empty_vao_), glEnable(GL_BLEND), glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    season_air_.EachBreath(time, [&](const auto &b, bool away, int x, int y, int r, float a) {
      if (away != behind) return;
      const float at = away ? b.y - 5 : b.y, g = terrain_.GroundAt(b.x, at), low = terrain_.GroundAt(b.x, b.foot);
      sh.Set("uFrom", Vec3{ b.x, (g + 0.5f) * kStretch, at + g }), sh.Set("uFoot", Vec3{ b.x, low * kStretch, b.foot + low }), sh.Set("uSink", b.sink), sh.Set("uPuff", Vec3{ (float)x, (float)y, (float)r }), sh.Set("uDense", a);
      glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    });
    glDisable(GL_BLEND);
  };
  breath(true);
  if (const int figures = spr_count_ - ghosts_ - cloak_count_; figures > 0) {  // into the same picture, over what stands behind them
    const Shader &sh = *mirror_figure_sh_;
    sh.Use(), sh.Set("uTex", 0), sh.Set("uAux", 1), sh.Set("uSprites", 2), sh.Set("uPixel", 2.0f * px / rh), sh.Set("uPx", (float)px), sh.Set("uSize", (float)rw, (float)rh);
    sh.Set("uTime", std::fmod(time, 1000.0f)), sh.Set("uStretch", kStretch), sh.Set("uBack", Inverse(vp)), sh.Set("uEye", eye), sh.Set("uFwd", fwd);
    BindTex(2, sprite_tex_), BindTex(1, scene_aux_), BindTex(0, scene_color_), glBindVertexArray(spr_vao_);
    glEnable(GL_BLEND), glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA), glBlendEquation(GL_FUNC_ADD);
    for (int water = 0; water < 2; water++) sh.Set("uWater", (float)water), sh.Set("uDeep", water ? 11.0f : 6.0f), glDrawArrays(GL_TRIANGLES, 0, figures);
    glDisable(GL_BLEND), glBindVertexArray(empty_vao_);
  }
  breath(false);
  if (!mirror_fbo_) glGenFramebuffers(1, &mirror_fbo_);  // the picture alone, its depth is read meanwhile
  glBindFramebuffer(GL_FRAMEBUFFER, mirror_fbo_), glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, scene_color_, 0);
  glViewport(0, 0, rw, rh), glEnable(GL_BLEND), glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
  mirror_mix_sh_->Use(), mirror_mix_sh_->Set("uTex", 0), mirror_mix_sh_->Set("uAux", 1), mirror_mix_sh_->Set("uPx", (float)px);
  mirror_mix_sh_->Set("uSize", (float)rw, (float)rh), mirror_mix_sh_->Set("uBack", Inverse(vp)), mirror_mix_sh_->Set("uViewProj", vp), mirror_mix_sh_->Set("uEye", eye), mirror_mix_sh_->Set("uFwd", fwd);
  BindTex(1, scene_aux_), BindTex(0, mirror_soft_.tex), glDrawArrays(GL_TRIANGLES, 0, 3);
  glDisable(GL_BLEND), glEnable(GL_DEPTH_TEST), glBindFramebuffer(GL_FRAMEBUFFER, scene_fbo_);
}

void Renderer::DrawSmoke(const Mat4 &vp, const Vec3 &eye, const Vec3 &fwd, float ground, float time, int rw, int rh) {
  if (!keys_on_ || haze_ < 0.02f) return;
  const int px = std::max((int)std::round(rh / (2 * kTanHalfFov * kDistance)), 1);  // like the pixels of the figures
  smoke_.Resize((rw + px - 1) / px, (rh + px - 1) / px, GL_RGBA16F);
  glBindTexture(GL_TEXTURE_2D, smoke_.tex), glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  const float none[4] = {};
  glDisable(GL_BLEND), glDisable(GL_DEPTH_TEST), glBindVertexArray(empty_vao_);
  smoke_.Bind(), glClearBufferfv(GL_COLOR, 0, none);
  smoke_sh_->Use(), smoke_sh_->Set("uStretch", g_stretch), smoke_sh_->Set("uAux", 0), smoke_sh_->Set("uBack", Inverse(vp)), smoke_sh_->Set("uEye", eye), smoke_sh_->Set("uFwd", fwd);
  smoke_sh_->Set("uBase", ground), smoke_sh_->Set("uTime", std::fmod(time, 1000.0f)), smoke_sh_->Set("uThick", haze_ * (spell_kind_ == kHd2dSpell_Fire ? 0.0013f : 0.0011f));
  SetKeys(*smoke_sh_), BindTex(0, scene_aux_), glDrawArrays(GL_TRIANGLES, 0, 3);
  glBindFramebuffer(GL_FRAMEBUFFER, scene_fbo_), glViewport(0, 0, smoke_.w * px, smoke_.h * px);
  glEnable(GL_BLEND), glBlendFunc(GL_ONE, GL_ONE), glColorMaski(1, GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
  copy_sh_->Use(), copy_sh_->Set("uTex", 0), BindTex(0, smoke_.tex), glDrawArrays(GL_TRIANGLES, 0, 3);
  glColorMaski(1, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE), glDisable(GL_BLEND), glEnable(GL_DEPTH_TEST), glViewport(0, 0, rw, rh);
}

void Renderer::MoveCloak(const Hd2dScene &s, float time, float dt) {
  const float step = std::min(dt, 0.05f) * 2.2f;
  const bool moves = s.focus_x != cloak_x_ || s.focus_y != cloak_y_;
  cloak_x_ = s.focus_x, cloak_y_ = s.focus_y;
  cloak_moves_ = std::min(std::max(cloak_moves_ + (moves ? step * 2 : -step), 0.0f), 1.0f);
  cloak_ = s.caped ? std::min(cloak_ + step, 1.0f) : std::max(cloak_ - step, 0.0f), cloak_time_ = std::fmod(time, 600.0f);
}

// Comes right after the figures, so everything that stands in front of him treats him like one.
void Renderer::DrawCloak(const Shader &then) {
  if (!cloak_count_) return;
  const int rw = scene_w_, rh = scene_h_;
  if (!behind_) behind_ = MakeTexture(GL_NEAREST);
  glActiveTexture(GL_TEXTURE0), glBindTexture(GL_TEXTURE_2D, behind_);
  glReadBuffer(GL_COLOR_ATTACHMENT0), glCopyTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, 0, 0, rw, rh, 0);
  cloak_sh_->Use(), cloak_sh_->Set("uBehind", 0), cloak_sh_->Set("uSprites", 1), cloak_sh_->Set("uFrom", cloak_from_[0], cloak_from_[1]);
  cloak_sh_->Set("uTime", cloak_time_), cloak_sh_->Set("uOn", cloak_), cloak_sh_->Set("uMoves", cloak_moves_), cloak_sh_->Set("uFilters", filters_ ? 1.0f : 0.0f);
  cloak_sh_->Set("uDot", std::max(std::round(rh / (2 * kTanHalfFov * kDistance)), 1.0f));
  BindTex(1, sprite_tex_);
  glColorMaski(1, GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
  glBindVertexArray(spr_vao_), glDrawArrays(GL_TRIANGLES, spr_count_ - cloak_count_, cloak_count_);
  glColorMaski(1, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
  then.Use(), BindTex(1, sprite_tex_), BindTex(0, ground_.map.tex());
}

void Renderer::DrawGeometry(const Shader &sh) {
  sh.Set("uMap", 0), sh.Set("uSprites", 1), sh.Set("uStretch", g_stretch), sh.Set("uRise", g_stretch / kStretch);
  BindTex(1, sprite_tex_), BindTex(0, ground_.map.tex());
  glBindVertexArray(ground_.vao);
  // Only the map rows around the camera; rows further up and down are never on screen.
  GLint first[Terrain::kLayers];
  GLsizei count[Terrain::kLayers];
  for (int i = 0; i < Terrain::kLayers; i++)
    terrain_.Rows(i, view_top_, view_bottom_, &first[i], &count[i]);
  if (nowhere_) std::fill(count, count + Terrain::kLayers, 0);
  const bool room = &sh == scene_sh_ && terrain_.indoors() && !nowhere_;
  if (&sh == scene_sh_) sh.Set("uRoom", room ? 1.0f : 0.0f), sh.Set("uSouth", 0.0f);
  if (!room) {
    const bool open = &sh == scene_sh_ && reveal_ > 0;
    if (open) glEnable(GL_STENCIL_TEST), glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE), glStencilFunc(GL_ALWAYS, 1, 7), sh.Set("uFront", 1.0f);
    if (fades_) sh.Set("uShare", std::max(new_share_, 0.001f));
    if (terrain_.woods()) {  // the nearest trees first: then nothing is worked out for what they hide
      std::vector<GLint> from;
      std::vector<GLsizei> many;
      terrain_.RowsFromFront(2, view_top_, view_bottom_, &from, &many);
      if (!nowhere_ && !from.empty()) glMultiDrawArrays(GL_TRIANGLES, from.data(), many.data(), (GLsizei)from.size());
      count[2] = 0;
    }
    glMultiDrawArrays(GL_TRIANGLES, first, count, Terrain::kLayers);
    if (fades_) DrawFading(sh);
    DrawSprites(&sh == scene_sh_);
    if (&sh == scene_sh_) DrawCloak(sh);
    if (open) DrawFront(sh, first, count), glDisable(GL_STENCIL_TEST);
    if (&sh == scene_sh_) LookForLink(sh);
    return;
  }
  // The southern walls of a room stand between us and the floor behind them. They come last and
  // leave out every pixel where a figure can be seen. Things show through them.
  // In the stencil: 0 nothing but the pattern far below, 2 the room, 3 a figure, 6 a thing.
  glEnable(GL_STENCIL_TEST), glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
  glStencilFunc(GL_ALWAYS, 0, 3), sh.Set("uSouth", 3.0f);
  glMultiDrawArrays(GL_TRIANGLES, first, count, 2);
  glStencilFunc(GL_ALWAYS, 2, 3), sh.Set("uSouth", 0.0f), sh.Set("uFront", reveal_ > 0 ? 1.0f : 0.0f);
  glMultiDrawArrays(GL_TRIANGLES, first, count, 2);
  glStencilFunc(GL_ALWAYS, 6, 7);
  glDrawArrays(GL_TRIANGLES, first[2], count[2]);
  glStencilFunc(GL_ALWAYS, 3, 7);
  DrawSprites(&sh == scene_sh_), DrawCloak(sh);
  if (reveal_ > 0) DrawFront(sh, first, count);
  LookForLink(sh);
  glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
  // Around Link they are nearly gone.
  sh.Set("uSouth", 1.0f), sh.Set("uGlass", 1.0f), sh.Set("uWallTop", terrain_.wall_top()), glStencilFunc(GL_EQUAL, 2, 5);
  glEnablei(GL_BLEND, 0), glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
  glBindVertexArray(ground_.vao), glMultiDrawArrays(GL_TRIANGLES, first, count, 2);
  sh.Set("uGlass", 0.6f), glStencilFunc(GL_EQUAL, 6, 5);
  glMultiDrawArrays(GL_TRIANGLES, first, count, 2);
  // Last the pattern around the room: over them, but one can see through it.
  glStencilFunc(GL_EQUAL, 0, 5), glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
  sh.Set("uSouth", 2.0f), sh.Set("uGlass", 1.0f);
  glEnable(GL_BLEND), glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA), glColorMaski(1, GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
  glMultiDrawArrays(GL_TRIANGLES, first, count, 2);
  sh.Set("uGlass", 0.65f), glStencilFunc(GL_EQUAL, 1, 1);
  glMultiDrawArrays(GL_TRIANGLES, first, count, 2);
  glStencilFunc(GL_EQUAL, 4, 4);
  glMultiDrawArrays(GL_TRIANGLES, first, count, 2);
  // Right behind a southern edge: closed where nothing is below.
  sh.Set("uSouth", 4.0f), sh.Set("uGlass", 1.0f), glStencilFunc(GL_EQUAL, 0, 3);
  glMultiDrawArrays(GL_TRIANGLES, first, count, 2);
  sh.Set("uGlass", 0.8f), glStencilFunc(GL_EQUAL, 2, 7);
  glMultiDrawArrays(GL_TRIANGLES, first, count, 2);
  sh.Set("uGlass", 0.4f), glStencilFunc(GL_EQUAL, 6, 7);
  glMultiDrawArrays(GL_TRIANGLES, first, count, 2);
  sh.Set("uGlass", 0.25f), glStencilFunc(GL_EQUAL, 3, 3);
  glMultiDrawArrays(GL_TRIANGLES, first, count, 2);
  glDisable(GL_BLEND), glColorMaski(1, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
  sh.Set("uSouth", 0.0f), glDisable(GL_STENCIL_TEST);
}

// The ground of the area he has left, in all pixels that the new one has left out.
void Renderer::DrawFading(const Shader &sh) {
  GLint first[Terrain::kLayers];
  GLsizei count[Terrain::kLayers];
  for (int i = 0; i < Terrain::kLayers; i++) fades_->terrain.Rows(i, view_top_, view_bottom_, &first[i], &count[i]);
  sh.Set("uShare", -std::max(new_share_, 0.001f)), sh.Set("uLevel", fades_level_), BindTex(0, fades_->map.tex());
  glBindVertexArray(fades_->vao), glMultiDrawArrays(GL_TRIANGLES, first, count, Terrain::kLayers);
  sh.Set("uShare", 0.0f), sh.Set("uLevel", 0.0f), BindTex(0, ground_.map.tex());
  glBindVertexArray(ground_.vao);
}

// What hides Link, drawn over everything else. In the window one sees through it, but only where there is something behind.
void Renderer::DrawFront(const Shader &sh, const GLint *first, const GLsizei *count) {
  glBindVertexArray(ground_.vao);
  auto draw = [&](float front) {
    sh.Set("uFront", front), glMultiDrawArrays(GL_TRIANGLES, first, count, Terrain::kLayers);
    if (crown_count_) glBindVertexArray(spr_vao_), glDrawArrays(GL_TRIANGLES, crown_first_, crown_count_), glBindVertexArray(ground_.vao);
  };
  glStencilFunc(GL_ALWAYS, 0, 7), glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP), glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
  draw(3);  // only the depth, so that the nearest one counts
  glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
  glStencilFunc(GL_EQUAL, 0, 7), glStencilOp(GL_KEEP, GL_KEEP, GL_INVERT), glStencilMask(2);
  draw(3);
  glStencilMask(255), glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP), glStencilFunc(GL_NOTEQUAL, 0, 7);
  glEnablei(GL_BLEND, 0), glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA), glColorMaski(1, GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
  draw(2);
  glDisable(GL_BLEND), glColorMaski(1, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
  sh.Set("uFront", 0.0f);
}

// Counts how much of Link is hidden. The answer comes a picture or two later.
void Renderer::LookForLink(const Shader &sh) {
  if (!seen_[0]) glGenQueries(2, seen_);
  if (asked_) {
    GLuint done = 0, all = 0, below = 0;
    glGetQueryObjectuiv(seen_[1], GL_QUERY_RESULT_AVAILABLE, &done);
    if (done) {
      glGetQueryObjectuiv(seen_[0], GL_QUERY_RESULT, &all), glGetQueryObjectuiv(seen_[1], GL_QUERY_RESULT, &below);
      // The flames of a spell in front of him do not count.
      if (!grand_ && haze_ <= 0) hidden_ = all > 0 && below > all * (hidden_ ? 0.12f : 0.25f), asked_ = false;
    }
  }
  if (in_mouth_ || in_log_ || !g_hd2d_prefs.see_link) hidden_ = false, reveal_ = 0;  // he disappears in it
  reveal_ = std::min(std::max(reveal_ + (hidden_ ? 0.1f : -0.1f), 0.0f), 1.0f);
  if (asked_) return;
  if (link_first_.empty()) { hidden_ = false; return; }
  const GLboolean stencil = glIsEnabled(GL_STENCIL_TEST);
  glDisable(GL_STENCIL_TEST), glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE), glDepthMask(GL_FALSE);
  glBindVertexArray(spr_vao_), sh.Set("uNudge", 0.0012f);  // his own pieces, one behind the other, do not count
  for (int k = 0; k < 2; k++) {
    glDepthFunc(k ? GL_GREATER : GL_ALWAYS), glBeginQuery(GL_SAMPLES_PASSED, seen_[k]);
    glMultiDrawArrays(GL_TRIANGLES, link_first_.data(), link_count_.data(), (GLsizei)link_first_.size());
    glEndQuery(GL_SAMPLES_PASSED);
  }
  sh.Set("uNudge", 0.0f), glDepthFunc(GL_LEQUAL), glDepthMask(GL_TRUE), glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
  if (stencil) glEnable(GL_STENCIL_TEST);
  asked_ = true;
  if (g_hd2d_dev_hidden >= 0 || getenv("SPUR")) {  // for checks: at once
    GLuint all = 0, below = 0;
    glGetQueryObjectuiv(seen_[0], GL_QUERY_RESULT, &all), glGetQueryObjectuiv(seen_[1], GL_QUERY_RESULT, &below);
    g_hd2d_dev_hidden = all ? (float)below / all : 0;
    if (getenv("SPUR")) printf("spur pieces %d seen %d covered %d\n", (int)link_first_.size(), (int)all, (int)below);
  }
}

// floating pollen
// Every drop falls down to the ground at a place of its own and splashes there. On water it leaves a ring.
void Renderer::DrawRain(const Mat4 &vp, const Vec3 &at, float time, int rw, int rh, float much, float slant, float light) {
  const int kDrops = (int)(1360 * much);
  const float kWide = 620, kLong = 580, kHigh = 170, kSpeed = 430, kSlant = slant, kSplash = 0.16f;
  const float px = std::max(std::round(rh / (2 * kTanHalfFov * kDistance)), 1.0f);  // like the pixels of the figures
  std::vector<float> out;
  auto noise = [](uint32_t a, uint32_t b) {
    uint32_t h = a * 374761393u + b * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return ((h ^ (h >> 16)) & 0xffffff) / 16777216.0f;
  };
  const float bright = light;
  auto quad = [&](const Vec3 &a, const Vec3 &b, float x0, float y0, float x1, float y1, float white, float alpha) {  // b: the upper end
    const float light = white * bright;
    const float c[4] = { 0.50f * light, 0.63f * light, 0.80f * light, alpha };
    for (int k : { 0, 1, 2, 0, 2, 3 }) {
      const bool right = k == 1 || k == 2, up = k > 1;
      const Vec3 &p = up ? b : a;
      out.insert(out.end(), { p.x, p.y, p.z, right ? x1 : x0, up ? y1 : y0, c[0], c[1], c[2], c[3] });
    }
  };
  for (int i = 0; i < kDrops; i++) {
    const float fall = kHigh / kSpeed, period = fall + kSplash + 0.25f * noise(i, 7), t = time / period + noise(i, 3);
    const uint32_t turn = (uint32_t)std::floor(t);
    const float now = (t - turn) * period;
    if (now > fall + kSplash) continue;
    const float left = at.x - kWide / 2, top = at.z - at.y / g_stretch - 330;  // the ground may lie high or low, and the lowest drops land below the picture
    float x = noise(i, turn * 2 + 11) * kWide, y = noise(i, turn * 2 + 12) * kLong;
    x += std::ceil((left - x) / kWide) * kWide, y += std::ceil((top - y) / kLong) * kLong;  // the same place while the camera moves
    const float ground = terrain_.GroundAt(x, y);
    auto point = [&](float dx, float h) { return Vec3{ x + dx, Up(ground, h), y + ground }; };
    if (now < fall) {
      const float h = kHigh - now * kSpeed, tail = h + 13;
      const Vec3 a = point(h * kSlant, h), b = point(tail * kSlant, tail);
      quad(a, b, 0, 0, 1, 0, 1.0f, 0.5f);
      continue;
    }
    const int step = std::min((int)((now - fall) / kSplash * 3), 2);
    const Vec3 a = point(0, 0.5f);
    if (terrain_.WaterAt(x, y)) {  // a ring that grows
      const float r = 1.0f + step * 2, v = step ? 2 : 1, f = 0.7f - step * 0.2f;
      if (step) {  // round, not a box
        const float in = r - 2;
        for (float side : { v, -v }) quad(a, a, -in, side, in + 1, side + 1, 1.25f, f);
        for (float side : { v - 1, 1 - v }) quad(a, a, -r, side, -in, side + 1, 1.25f, f), quad(a, a, in + 1, side, r + 1, side + 1, 1.25f, f);
        quad(a, a, -r - 1, 0, -r, 1, 1.25f, f), quad(a, a, r + 1, 0, r + 2, 1, 1.25f, f);
      } else quad(a, a, -r, 0, r + 1, 1, 1.25f, f);
    } else if (step == 0) quad(a, a, -1, 0, 2, 1, 1.2f, 0.7f);
    else {
      const float r = 1.0f + step, h = step == 1 ? 2 : 1;
      quad(a, a, -r, h, -r + 1, h + 1, 1.2f, 0.65f), quad(a, a, r, h, r + 1, h + 1, 1.2f, 0.65f);
      if (step == 1) quad(a, a, 0, 3, 1, 4, 1.2f, 0.65f);
    }
  }
  glEnable(GL_BLEND), glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA), glDepthMask(GL_FALSE);
  glColorMaski(1, GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
  rain_sh_->Use(), rain_sh_->Set("uViewProj", vp), rain_sh_->Set("uPixel", 2 * px / rw, 2 * px / rh);
  glBindVertexArray(rain_vao_), glBindBuffer(GL_ARRAY_BUFFER, rain_vbo_);
  glBufferData(GL_ARRAY_BUFFER, out.size() * sizeof(float), out.data(), GL_STREAM_DRAW);
  glDrawArrays(GL_TRIANGLES, 0, (GLsizei)(out.size() / 9));
  glColorMaski(1, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
}

// Where the falling water ends drops jump up, and small clouds of foam swell and fade.
void Renderer::DrawSpray(const Hd2dScene &s, const Mat4 &vp, float time, int rw, int rh) {
  const float px = std::max(std::round(rh / (2 * kTanHalfFov * kDistance)), 1.0f);
  float now = 0, full = 1;
  for (int i = 32; i < 128; i++)
    for (int k = 0; k < 15; k += 5) now += s.cgram[i] >> k & 31, full += s.full_colours[i] >> k & 31;
  const float bright = std::min(now / full, 1.0f);
  auto noise = [](uint32_t a, uint32_t b) {
    uint32_t h = a * 374761393u + b * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return ((h ^ (h >> 16)) & 0xffffff) / 16777216.0f;
  };
  std::vector<float> out;
  auto quad = [&](const Vec3 &p, float x0, float y0, float x1, float y1, float white, float alpha) {
    const float c[4] = { (0.45f + 0.47f * white) * bright, (0.71f + 0.25f * white) * bright, (0.97f + 0.03f * white) * bright, alpha };
    for (int k : { 0, 1, 2, 0, 2, 3 }) out.insert(out.end(), { p.x, p.y, p.z, k == 1 || k == 2 ? x1 : x0, k > 1 ? y1 : y0, c[0], c[1], c[2], c[3] });
  };
  uint32_t id = 0;
  for (const Terrain::Foot &foot : terrain_.feet()) {  // one for each cell of its width
    for (int i = 0; i < 7; i++, id++) {
      const bool cloud = i >= 5;
      const float period = cloud ? 0.9f + 0.5f * noise(id, 1) : 0.45f + 0.35f * noise(id, 1), t = time / period + noise(id, 2);
      const uint32_t turn = (uint32_t)std::floor(t);
      const float part = t - turn, x = foot.x + noise(id, turn * 3 + 5) * 8, y = foot.z + (noise(id, turn * 3 + 6) - 0.3f) * 6;
      if (cloud) {
        const int step = (int)(part * 4), r = step == 0 || step == 3 ? 1 : 2;
        const Vec3 p{ x, Up(foot.y, part * 3), y + 2 + foot.y };
        const float f = step == 3 ? 0.3f : 0.5f, w = 0.35f + 0.5f * noise(id, 3);
        quad(p, (float)-r, 0, r + 1.0f, (float)r, w, f), quad(p, 1.0f - r, (float)r, (float)r, r + 1.0f, w, f);
      } else {
        const float high = 4 + 8 * noise(id, turn * 3 + 7), h = 4 * high * part * (1 - part), away = part * 7 * noise(id, turn * 3 + 8), side = (noise(id, turn * 3 + 9) - 0.5f) * 6 * part;
        const Vec3 p{ x + side, Up(foot.y, h + 0.5f), y + away + foot.y };
        const float r = noise(id, 4) < 0.35f && part < 0.6f ? 2 : 1;
        quad(p, 0, 0, r, r, noise(id, 3), 0.9f);
      }
    }
  }
  if (out.empty()) return;
  glEnable(GL_BLEND), glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA), glDepthMask(GL_FALSE);
  glColorMaski(1, GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
  rain_sh_->Use(), rain_sh_->Set("uViewProj", vp), rain_sh_->Set("uPixel", 2 * px / rw, 2 * px / rh);
  glBindVertexArray(rain_vao_), glBindBuffer(GL_ARRAY_BUFFER, rain_vbo_);
  glBufferData(GL_ARRAY_BUFFER, out.size() * sizeof(float), out.data(), GL_STREAM_DRAW);
  glDrawArrays(GL_TRIANGLES, 0, (GLsizei)(out.size() / 9));
  glColorMaski(1, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
}

void Renderer::DrawMotes(const Mat4 &vp, const Vec3 &at, float time, int rh) {
  glEnable(GL_BLEND), glBlendFunc(GL_ONE, GL_ONE), glDepthMask(GL_FALSE), glEnable(0x8642 /* GL_PROGRAM_POINT_SIZE */);
  glColorMaski(1, GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
  mote_sh_->Use(), mote_sh_->Set("uViewProj", vp), mote_sh_->Set("uTime", time), mote_sh_->Set("uCenter", at);
  mote_sh_->Set("uSize", rh * 1.6f), mote_sh_->Set("uColor", Vec3{ 0.62f * day_.tint[0], 0.56f * day_.tint[1], 0.32f * day_.tint[2] });
  glBindVertexArray(mote_vao_), glDrawArrays(GL_POINTS, 0, 90);
  glColorMaski(1, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
}

// Contact shadows, depth of field and bloom. Returns the bloom texture.
void Renderer::DrawWarp(const Hd2dScene &s, int rw, int rh, const float (&ring)[4]) {
  if (!warp_fbo_) glGenFramebuffers(1, &warp_fbo_), warp_color_ = MakeTexture(GL_NEAREST), warp_aux_ = MakeTexture(GL_NEAREST);
  glBindFramebuffer(GL_FRAMEBUFFER, warp_fbo_);
  if (warp_w_ != rw || warp_h_ != rh) {
    warp_w_ = rw, warp_h_ = rh;
    glBindTexture(GL_TEXTURE_2D, warp_color_), glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, rw, rh, 0, GL_RGBA, GL_FLOAT, nullptr);
    glBindTexture(GL_TEXTURE_2D, warp_aux_), glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, rw, rh, 0, GL_RGBA, GL_FLOAT, nullptr);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, warp_color_, 0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, warp_aux_, 0);
  }
  const GLenum bufs[2] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1 };
  glDrawBuffers(2, bufs), glViewport(0, 0, rw, rh);
  warp_sh_->Use(), warp_sh_->Set("uTex", 0), warp_sh_->Set("uAux", 1);
  glUniform1fv(glGetUniformLocation(warp_sh_->id(), "uWave"), 30, s.wave);
  warp_sh_->Set("uRing", ring);
  BindTex(1, scene_aux_), BindTex(0, scene_color_);
  glBindVertexArray(empty_vao_), glDrawArrays(GL_TRIANGLES, 0, 3);
  glBindFramebuffer(GL_READ_FRAMEBUFFER, warp_fbo_), glBindFramebuffer(GL_DRAW_FRAMEBUFFER, scene_fbo_);
  for (int i = 0; i < 2; i++) {
    const GLenum to[2] = { i ? (GLenum)GL_NONE : (GLenum)GL_COLOR_ATTACHMENT0, i ? (GLenum)GL_COLOR_ATTACHMENT1 : (GLenum)GL_NONE };
    glReadBuffer(bufs[i]), glDrawBuffers(2, to);
    glBlitFramebuffer(0, 0, rw, rh, 0, 0, rw, rh, GL_COLOR_BUFFER_BIT, GL_NEAREST);
  }
  glDrawBuffers(2, bufs), glBindFramebuffer(GL_FRAMEBUFFER, scene_fbo_);
  // Link stands still in all of this. His pieces in front come last.
  scene_sh_->Use(), scene_sh_->Set("uSouth", 0.0f), scene_sh_->Set("uFront", 0.0f);
  BindTex(3, cover_tex_), BindTex(2, shadow_tex_), BindTex(1, sprite_tex_), BindTex(0, ground_.map.tex());
  glBindVertexArray(spr_vao_);
  for (size_t i = link_first_.size(); i-- > 0;) glDrawArrays(GL_TRIANGLES, link_first_[i], link_count_[i]);
}

GLuint Renderer::PostEffects(int rw, int rh, float aspect, float link_z) {
  int hw = std::max(rw / 2, 1), hh = std::max(rh / 2, 1);
  int ah = std::min(hh, 400), aw = std::max(hw * ah / hh, 1);
  ao_.Resize(aw, ah, GL_R8), ao2_.Resize(aw, ah, GL_R8), dof_.Resize(hw, hh, GL_RGBA16F);
  ao_sh_->Use(), ao_sh_->Set("uAux", 0), ao_sh_->Set("uTan", kTanHalfFov * aspect, kTanHalfFov);
  BindTex(0, scene_aux_), Pass(ao_);
  blur_sh_->Use(), blur_sh_->Set("uTex", 0);
  blur_sh_->Set("uStep", 1.0f / aw, 0.0f), BindTex(0, ao_.tex), Pass(ao2_);
  blur_sh_->Set("uStep", 0.0f, 1.0f / ah), BindTex(0, ao2_.tex), Pass(ao_);

  dof_sh_->Use(), dof_sh_->Set("uTex", 0), dof_sh_->Set("uAux", 1), dof_sh_->Set("uAo", 2);
  dof_sh_->Set("uFocus", link_z), dof_sh_->Set("uAspect", aspect), dof_sh_->Set("uStrength", 1.0f);
  BindTex(2, ao_.tex), BindTex(1, scene_aux_), BindTex(0, scene_color_), Pass(dof_);

  GLuint src = dof_.tex;
  for (int i = 0; i < 3; i++) {
    int bw = std::max(rw >> (i + 2), 1), bh = std::max(rh >> (i + 2), 1);
    bloom_[i][0].Resize(bw, bh, GL_RGBA16F), bloom_[i][1].Resize(bw, bh, GL_RGBA16F);
    if (i == 0) bright_sh_->Use(), bright_sh_->Set("uTex", 0), bright_sh_->Set("uFrom", bloom_from_), BindTex(0, src), Pass(bloom_[i][0]);
    blur_sh_->Use();
    blur_sh_->Set("uStep", 1.4f / bw, 0.0f), BindTex(0, i ? src : bloom_[i][0].tex), Pass(bloom_[i][1]);
    blur_sh_->Set("uStep", 0.0f, 1.4f / bh), BindTex(0, bloom_[i][1].tex), Pass(bloom_[i][0]);
    src = bloom_[i][0].tex;
  }
  return src;
}

bool Renderer::Draw(GLuint flat_tex, int flat_w, int flat_h, GLuint target, int width, int height) {
  g_seamless_wanted = enabled_ && g_hd2d_prefs.seamless;  // the original picture can only show the loaded area
  auto now = std::chrono::steady_clock::now();
  if (g_hd2d_dev_tick >= 0) now = start_ + std::chrono::microseconds((long long)g_hd2d_dev_tick * 1000000 / 60);  // a film: every picture is 1/60 s
  float dt = std::min(std::chrono::duration<float>(now - last_).count(), 0.1f);
  const Hd2dStage &stage = *Hd2dStage_Capture();
  const bool on_stage = enabled_ && stage.kind != kHd2dStage_None && width >= 16 && height >= 16;
  if (on_stage && !in_land_) {
    if (!ready_) Init();
    const float clock = std::chrono::duration<float>(now - start_).count();
    const bool title = stage.kind == kHd2dStage_Title || stage.kind == kHd2dStage_Menu;
    if (title) land_ = Hd2dScene_Land(clock);  // in time, it takes a moment
    if (!stage.land) land_shown_ = 0;
    else {
      land_shown_ = instant_ ? 1 : std::min(land_shown_ + dt * 0.5f, 1.0f);
      in_land_ = true;
      const float zoom = g_hd2d_dev_zoom;
      g_hd2d_dev_zoom = 1.3f;
      Draw(flat_tex, flat_w, flat_h, target, width, height);
      g_hd2d_dev_zoom = zoom;
      in_land_ = false;
      Hd2dFar_SetView(nullptr);
    }
    if (!title || !stage.land) last_ = now, mix_ = 0, have_ground_ = have_window_ = false;
    mix_ = 1;
    return stage_view_.Draw(stage, target, width, height, clock, dt, filters_);
  }
  if (in_land_) land_->brightness = stage.brightness * land_shown_ * (stage.names ? 0.55f : stage.kind == kHd2dStage_Menu ? 0.62f : 1.0f);
  const Hd2dScene &s = in_land_ ? *land_ : *Hd2dScene_Capture();
  last_ = now;
  bool on = enabled_ && s.valid;
  if (instant_) mix_ = on ? 1.0f : 0.0f;
  else mix_ = std::min(std::max(mix_ + (on ? dt : -dt) / 0.35f, 0.0f), 1.0f);
  if (s.black && enabled_ && width >= 16 && height >= 16) {
    mix_ = 1, have_ground_ = have_window_ = false;  // the next place begins in 3D at once
    Hd2dFar_SetView(nullptr);
    glBindFramebuffer(GL_FRAMEBUFFER, target), glDisable(GL_SCISSOR_TEST), glClearColor(0, 0, 0, 1), glClear(GL_COLOR_BUFFER_BIT);
    return true;
  }
  if (!s.valid) mix_ = 0, have_ground_ = have_window_ = false;
  // The menus and the story are arranged for the usual camera.
  const bool steep = Hd2dHeightMap() && s.indoors;
  g_stretch = steep ? kStretch * std::tan((kHd2dWall_Most - g_hd2d_prefs.wall_less) * 3.14159f / 180) : kStretch;
  const float pitch = in_land_ || s.staged ? kUsualPitch : (41.0f + g_hd2d_prefs.angle) * 3.14159f / 180;
  if (in_land_ || instant_ || !have_ground_ || std::fabs(pitch - g_pitch) < 0.002f) g_pitch = pitch;
  else g_pitch += (pitch - g_pitch) * (1 - std::exp(-dt / 0.07f));
  if (mix_ <= 0 || width < 16 || height < 16) {
    Hd2dFar_SetView(nullptr);
    return false;
  }
  if (!ready_) Init();

  float time = std::chrono::duration<float>(now - start_).count();
  if (getenv("TIME")) time += (float)atof(getenv("TIME"));  // for checks: what happens later
  float aspect = (float)width / height;

  glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
  glActiveTexture(GL_TEXTURE0);
  glDisable(GL_BLEND), glDisable(GL_CULL_FACE), glDisable(GL_SCISSOR_TEST);
  // The painted leaves of some woods face the camera. They are made again once it has come to rest.
  const bool turned = terrain_.leaves() && std::fabs(terrain_.leaf_pitch() - pitch) > 0.001f && g_pitch == pitch;
  if (terrain_version_ != s.map_version || turned) {
    terrain_version_ = s.map_version;
    std::vector<std::pair<int, int>> changed;
    const bool ready = take_ && take_ == s.map_version;
    take_ = 0;
    if (!ready && !turned && !getenv("FULL") && terrain_.Clear(s, &changed)) {
      glBindBuffer(GL_ARRAY_BUFFER, ground_.vbo);
      for (const auto &c : changed) glBufferSubData(GL_ARRAY_BUFFER, c.first * sizeof(Vertex), (c.second - c.first) * sizeof(Vertex), terrain_.vertices().data() + c.first);
    } else {
    // Another area counts its heights from another level. Nobody shall see that.
    float before = terrain_.GroundAt(s.focus_x, s.focus_y, s.below);
    fades_ = nullptr;
    if (ready) std::swap(ground_, next_);
    else {
      if (!turned && !s.crossing) fades_ = ahead_.Take(s, ground_, pitch), new_share_ = 0;
      if (!fades_) ahead_.Wait(), terrain_.SetLeafPitch(pitch), terrain_.Build(s), ground_.sent = 0, ground_.Send();
    }
    before = terrain_.GroundAt(s.focus_x, s.focus_y, s.below) - before;
    smooth_ground_ += before, link_h_ += before, fades_level_ = before;
    if (!s.open_world) fades_ = nullptr;
    }
  }
  new_share_ += std::min(dt, 0.05f) / 0.45f;
  if (new_share_ >= 1 || !s.open_world || instant_) fades_ = nullptr;
  if (s.open_world && !s.crossing && !in_land_) ahead_.Work(s, pitch, fades_);
  in_mouth_ = s.in_mouth, warp_ = s.warp, nowhere_ = s.nowhere;
  ground_.map.Update(s, terrain_.spare(), terrain_.painted());  // after the terrain, which knows the spare cells
  ground_.map.Flow(s, time);
  UploadHud(s);
  if ((s.cover_on || s.cover_behind) && !s.cover_stays) UploadCover(s);

  // Camera: looks at the centre of the original view, so the game's own scrolling is kept.
  if (s.jump.on && have_ground_) {  // in the air his height changes evenly, whatever lies below him
    const float land = terrain_.GroundAt(s.jump.x, s.jump.y);
    if (jump_id_ == s.jump.id && jump_left_ > 0) link_h_ = land + (link_h_ - land) * std::min(s.jump.left / jump_left_, 1.0f);
    jump_front_ = s.jump.y + land;
    jump_id_ = s.jump.id, jump_left_ = s.jump.left;
  } else if (!s.in_pipe || !have_ground_) {  // a pipe stays at the height of its mouth
    link_h_ = terrain_.FeetAt(s.focus_x, s.focus_y, s.focus_y, s.below);
  }
  // The picture starts and stops a little later than Link. Another place far away is there at once.
  float view_x = s.view_x, view_y = s.view_y;
  if (have_ground_ && !instant_ && !in_land_ && g_hd2d_prefs.soft && s.white < 1 && std::hypot(view_x - soft_x_, view_y - soft_y_) < 120) {
    const float t = 1 - std::exp(-std::min(dt, 0.1f) / 0.11f);
    view_x = soft_x_ + (view_x - soft_x_) * t, view_y = soft_y_ + (view_y - soft_y_) * t;
  }
  soft_x_ = view_x, soft_y_ = view_y;
  float ground = link_h_;
  smooth_ground_ = have_ground_ && !instant_ && s.white < 1 ? smooth_ground_ + (ground - smooth_ground_) * std::min(dt * 5, 1.0f) : ground;
  have_ground_ = true;
  // The camera never shows what lies beyond the area. When Link walks into the next one, the
  // window moves along with him.
  // Inside there is nothing to hide around a room, the camera follows the game's.
  const float m = s.indoors || getenv("OPEN") ? -4000 : kHd2dMargin * 8;
  float area[4] = { s.x0 + m, s.y0 + m, s.x0 + s.w * 8 - m, s.y0 + s.h * 8 - m };
  if (s.crossing) area[0] = s.to_x0 + m, area[1] = s.to_y0 + m, area[2] = s.to_x0 + s.to_w * 8 - m, area[3] = s.to_y0 + s.to_w * 8 - m;
  else if (s.open_world && m > 0) {
    area[0] = area[1] = 0, area[2] = area[3] = 4096;  // only the world has an end
  }
  if (s.grove && m > 0) area[0] -= 72, area[1] -= 92, area[3] += 14, area[2] = s.x0 + m + 256 + 72;
  if (s.falls && m > 0) area[1] -= 100;  // the king of the Zoras comes up at the very edge
  bool jump = !have_window_ || area[0] > window_[2] + 32 || area[2] < window_[0] - 32 || area[1] > window_[3] + 32 || area[3] < window_[1] - 32;
  if (jump || memcmp(area, window_to_, sizeof(area)) != 0) {
    memcpy(window_from_, jump ? area : window_, sizeof(area)), memcpy(window_to_, area, sizeof(area));
    window_time_ = 0, pose_from_ = pose_;
    if (jump) window_time_ = 1;
  }
  if (s.white >= 1) window_time_ = 1;  // nobody sees it
  window_time_ = std::min(window_time_ + (instant_ ? 1 / 60.0f : dt) / 0.9f, 1.0f);
  memcpy(window_, window_to_, sizeof(window_));
  have_window_ = true;
  // Areas that no way leads to stay unseen. The camera only stops while Link is near enough to see them, so
  // that it is free along the rest of a border.
  {
    // How far the picture goes from Link, at this angle of the camera: the lower it looks, the further.
    const float away = kDistance * g_hd2d_dev_zoom, height = away * std::sin(g_pitch), back = away * std::cos(g_pitch), lens = std::atan(kTanHalfFov);
    const float far_ground = height / std::tan(g_pitch - lens) - back, near_ground = back - height / std::tan(g_pitch + lens);
    const float far_width = kTanHalfFov * away * aspect * (1 + far_ground * std::cos(g_pitch) / away);
    const float reach_x = far_width + 50, reach_north = far_ground + 45, reach_south = near_ground + 28, ramp = 96;
    auto near = [&](float away, float reach) { float t = std::min(std::max((reach + ramp - away) / ramp, 0.0f), 1.0f); return t * t * (3 - 2 * t); };
    auto smooth = [](float t) { t = std::min(std::max(t, 0.0f), 1.0f); return t * t * (3 - 2 * t); };
    // Where nothing stops it, a limit waits just outside of the picture, so that it comes in gently.
    // (The camera may be well away from him, held back on the other side, so this is generous.)
    const float outside[4] = { s.focus_x - reach_x - 140, s.focus_y - reach_north - 220, s.focus_x + reach_x + 140, s.focus_y + reach_south + 140 };
    const float inside[4] = { s.focus_x - 40, s.focus_y - 50, s.focus_x + 40, s.focus_y + 24 };  // Link stays in it
    float sum[4] = {}, total = 0;
    // How much an area counts: all of it deep inside, half on its border.
    auto counts = [&](const int *box) {
      const float out_x = std::max(std::max(box[0] - s.focus_x, s.focus_x - box[2]), 0.0f), out_y = std::max(std::max(box[1] - s.focus_y, s.focus_y - box[3]), 0.0f);
      const float depth = out_x > 0 || out_y > 0 ? -std::hypot(out_x, out_y) : std::min(std::min(s.focus_x - box[0], box[2] - s.focus_x), std::min(s.focus_y - box[1], box[3] - s.focus_y));
      return smooth(0.5f + depth / (2 * kSeamlessBlend));
    };
    for (int v = 0; v < s.num_views; v++) {
      const SeamlessView &view = s.views[v];
      const int *box = view.box;
      // Not one that a nearer area does not show, like the castle from the graveyard above it: it would
      // loosen the limit there.
      bool shut_off = false;
      for (int u = 0; u < s.num_views && !shut_off; u++) {
        const SeamlessView &other = s.views[u];
        for (int k = 0; u != v && k < other.num_hidden && !shut_off; k++)
          shut_off = other.hidden[k][0] == box[0] && other.hidden[k][1] == box[1] && counts(other.box) > counts(box);
      }
      if (shut_off) continue;
      float want[4] = { -4000, -4000, 8192, 8192 };
      for (int k = 0; k < view.num_hidden; k++) {
        const int *h = view.hidden[k];
        const bool above = h[3] <= box[1], below = h[1] >= box[3], to_left = h[2] <= box[0], to_right = h[0] >= box[2];
        const bool corner = (above || below) && (to_left || to_right);
        float wy = 1, wx = 1;  // how much of each of the two limits
        if (corner) {
          // At a corner one of the two is enough, both would stop the camera dead. If a whole side next to it is
          // hidden anyway, nothing is left to do. Else close to the border to the side it is the one above or below,
          // close to the border above or below the one to the side.
          bool covered = false;
          const float cx = to_left ? box[0] + 1 : box[2] - 1, cy = above ? box[1] + 1 : box[3] - 1;
          for (int q = 0; q < view.num_hidden && !covered; q++) {
            const int *o = view.hidden[q];
            covered = ((above ? o[3] <= box[1] : o[1] >= box[3]) && o[0] < cx && o[2] > cx) || ((to_left ? o[2] <= box[0] : o[0] >= box[2]) && o[1] < cy && o[3] > cy);
          }
          if (covered) continue;
          const float to_side = std::fabs(s.focus_x - (to_left ? box[0] : box[2])), to_end = std::fabs(s.focus_y - (above ? box[1] : box[3]));
          wy = smooth(0.5f + (to_end - to_side) / 80), wx = 1 - wy;
        }
        const float away_x = std::max(std::max(h[0] - s.focus_x, s.focus_x - h[2]), 0.0f), away_y = std::max(std::max(h[1] - s.focus_y, s.focus_y - h[3]), 0.0f);
        const float north = near(away_x, reach_x) * (corner ? near(away_y, above ? reach_north : reach_south) : 1) * wy;
        const float west = near(away_y, below ? reach_south : reach_north) * (corner ? near(away_x, reach_x) : 1) * wx;
        if (above && north > 0) want[1] = std::max(want[1], box[1] - (1 - north) * reach_north);
        if (below && north > 0) want[3] = std::min(want[3], box[3] + (1 - north) * reach_south);
        if (to_left && west > 0) want[0] = std::max(want[0], box[0] - (1 - west) * reach_x);
        if (to_right && west > 0) want[2] = std::min(want[2], box[2] + (1 - west) * reach_x);
      }
      const float weight = counts(box);
      for (int i = 0; i < 4; i++) {
        const float to = i < 2 ? std::min(std::max(want[i], outside[i]), inside[i]) : std::max(std::min(want[i], outside[i]), inside[i]);
        sum[i] += weight * to;
      }
      total += weight;
    }
    const float t = !have_limit_ || jump || instant_ || s.white >= 1 ? 1 : std::min(dt * 2.5f, 1.0f);
    for (int i = 0; i < 4; i++) limit_[i] += ((total > 0 ? sum[i] / total : outside[i]) - limit_[i]) * t;
    have_limit_ = true;
  }
  float win[4] = { std::max(window_[0], limit_[0]), std::max(window_[1], limit_[1]), std::min(window_[2], limit_[2]), std::min(window_[3], limit_[3]) };
  if (!s.open_world) memcpy(win, window_, sizeof(win));
  float shown[4];  // on the way to the next area both are visible
  for (int i = 0; i < 4; i++)
    shown[i] = window_time_ >= 1 ? window_[i] : i < 2 ? std::min(window_from_[i], window_to_[i]) : std::max(window_from_[i], window_to_[i]);
  if (s.grove) shown[3] += 110;  // the woods in the south are high, their place on the map lies further down
  // It stops as soon as the far corners of the picture reach the border, and Link walks on
  // from the middle to the edge of the picture. The lens moves sideways or
  // up for that, but never far: that distorts the perspective.
  const float kMostShift = 0.65f, kBelow = -14;  // the ground may lie lower than Link and is seen further out then
  float dist = kDistance * g_hd2d_dev_zoom, half_h = kTanHalfFov * dist, half_w = half_h * aspect;
  auto reach = [&](float shift, float above) {  // how far one sees behind the centre, at a height above the ground
    float h = dist * std::sin(g_pitch) + shift * half_h * std::cos(g_pitch) - above, back = dist * std::cos(g_pitch) - shift * half_h * std::sin(g_pitch);
    return h / std::tan(g_pitch - std::atan(kTanHalfFov * (1 - shift))) - back;
  };
  // A small area is narrower than the far end of the picture. The camera goes a little closer there.
  const float wide = win[2] - win[0], widest = 2 * half_w * (1 + reach(0, -84) * std::cos(g_pitch) / dist);
  dist *= std::min(std::max(wide / widest, 0.8f), 1.0f), half_h = kTanHalfFov * dist, half_w = half_h * aspect;
  float low = dist * std::cos(g_pitch) - dist * std::sin(g_pitch) / std::tan(g_pitch + std::atan(kTanHalfFov));  // the same towards the camera
  // Where the southern border lies higher than Link or the northern one lower, a low camera would see beyond it.
  // So much further it sees there for each step of height:
  auto south = [](float pitch) { return g_stretch / std::tan(pitch) - 1; };
  auto north = [](float pitch, float shift) { return g_stretch / std::tan(pitch - std::atan(kTanHalfFov * (1 - shift))) - 1; };
  float brink[2] = { 0, 0 };
  if (!s.indoors && g_pitch < kUsualPitch)
    for (int k = -8; k <= 8; k++) {
      brink[0] = std::max(brink[0], terrain_.GroundAt(view_x + half_w * k / 8, win[3] - 4) - smooth_ground_);
      brink[1] = std::max(brink[1], smooth_ground_ - terrain_.GroundAt(view_x + half_w * 1.4f * k / 8, win[1] + 4));
    }
  for (int k = 0; k < 2; k++) brink_[k] = have_brink_ && !instant_ && s.white < 1 ? brink_[k] + (brink[k] - brink_[k]) * std::min(dt * 5, 1.0f) : brink[k];
  float over = brink_[0] * std::max(south(g_pitch) - south(kUsualPitch), 0.0f);
  // Where a side of the world is not to be seen: what lies beyond may stand up into the picture, like the castle
  // for a low camera, or lie so deep that one looks past the line, like a moat for a steep one.
  float beyond = 0;
  if (s.open_world && limit_[3] < window_[3]) {
    const float per_height = g_stretch / std::tan(g_pitch + std::atan(kTanHalfFov)) - 1;  // further south per step up
    const float wide_near = half_w * 1.2f;
    beyond = 8;  // to spare: the very edge of the picture would still catch a sliver of it
    for (int i = -8; i <= 8; i++)
      for (int d = 2; d <= 130; d += 8)
        beyond = std::max(beyond, (terrain_.GroundAt(view_x + wide_near * i / 8, win[3] + d) - smooth_ground_) * per_height - d);
  }
  beyond_ = have_brink_ && !instant_ && s.white < 1 ? beyond_ + (beyond - beyond_) * std::min(dt * 5, 1.0f) : beyond;
  have_brink_ = true;
  const float end = win[3] - std::max(over, beyond_);
  const bool sky = s.y0 < 0 && !s.falls && !s.grove;  // north of the world the clouds go on, one may see more of them
  if (sky && g_pitch < kUsualPitch - 0.005f) shown[1] -= 350;
  auto start = [&](float shift) { return win[1] + (sky || s.sky_end ? 0 : brink_[1] * std::max(north(g_pitch, shift) - north(kUsualPitch, shift), 0.0f)); };
  float cy = std::max(std::min(view_y + 6, end - low - 2), start(0) + reach(0, kBelow));
  cy = std::max(cy, s.focus_y + 6 - low);  // Link's feet and
  const float air = 36 + std::min(std::max(s.focus_y - win[1], 0.0f) * 0.12f, 16.0f);  // more space the further he is from the border
  float up = 0;
  if (cy > s.focus_y + reach(0, air)) {     // his head have to stay in the picture
    while (up < kMostShift && start(up) + reach(up, kBelow) > s.focus_y + reach(up, air)) up += 1 / 256.0f;
    cy = s.focus_y + reach(up, air);
  }
  // Widths, as multiples of half_w: at the far end of the picture and where Link is.
  const float far_end = 1 + reach(up, kBelow) * std::cos(g_pitch) / dist, here = 1 + (cy - s.focus_y) * std::cos(g_pitch) / dist;
  const float left = win[0] + far_end * half_w, right = win[2] - far_end * half_w;
  // The far corners reach the border first. The lens moves sideways on the way there, so that the
  // camera can follow Link further and less of the map gets lost where he walks.
  const float bend = half_w * (far_end - 1), room = half_w * std::max(far_end - here, 0.05f);
  const float first = left - kMostShift * bend, last = right + kMostShift * bend, way = std::min((last - first) / 2, 110.0f);
  auto ease = [&](float past) { float t = std::min(std::max(past / std::max(way, 1.0f), 0.0f), 1.0f); return left < right ? kMostShift * t * t * (3 - 2 * t) : 0; };
  auto space = [](float to_border) { return std::min(std::max(to_border * 0.35f, 16.0f), 56.0f); };
  const float see_left = s.focus_x - space(s.focus_x - win[0]), see_right = s.focus_x + space(win[2] - s.focus_x);  // has to be in the picture
  float side = ease(view_x - (last - way)) - ease(first + way - view_x);
  side = std::max(side, std::min((see_right - here * half_w - right) / room, kMostShift));
  side = std::min(side, std::max((see_left + here * half_w - left) / room, -kMostShift));
  float cx = left < right ? std::min(std::max(view_x, left + side * bend), right + side * bend) : (left + right) / 2 + side * bend;
  const float middle = side * half_w * (1 - here);  // of what one sees where Link is, from cx
  cx = std::max(cx, see_right - here * half_w - middle);
  cx = std::min(cx, see_left + here * half_w - middle);

  // On the border the game moves Link a good step at once. The camera takes its time for that.
  if (window_time_ < 1) {
    const float now[2] = { cx, cy };
    for (int k = 0; k < 2; k++) {
      const float step = now[k] - live_[k];
      if (window_time_ > 0.05f && std::fabs(step - live_step_[k]) > 4) slip_[k] += step - live_step_[k];
      else live_step_[k] = step;
      live_[k] = now[k];
    }
  } else live_step_[0] = live_step_[1] = 0;
  if (jump || s.white >= 1) slip_[0] = slip_[1] = 0;
  for (float &v : slip_) v *= std::exp(-std::min(dt, 0.1f) / 0.16f), v = std::fabs(v) < 0.05f ? 0 : v;
  cx -= slip_[0], cy -= slip_[1];
  // Into another area it glides in one go, from where it was to where it shall be there.
  if (window_time_ < 1) {
    const float t = window_time_ * window_time_ * window_time_ * (window_time_ * (window_time_ * 6 - 15) + 10);
    auto between = [&](float a, float b) { return a + (b - a) * t; };
    cx = between(pose_from_.x, cx), cy = between(pose_from_.y, cy), dist = between(pose_from_.dist, dist), side = between(pose_from_.side, side), up = between(pose_from_.up, up);
    half_h = kTanHalfFov * dist, half_w = half_h * aspect, low = dist * std::cos(g_pitch) - dist * std::sin(g_pitch) / std::tan(g_pitch + std::atan(kTanHalfFov));
  }
  pose_ = { cx, cy, dist, side, up };

  Vec3 at = { cx, smooth_ground_ * g_stretch, cy + smooth_ground_ };
  Vec3 lens = { side * half_w, up * half_h * std::cos(g_pitch), -up * half_h * std::sin(g_pitch) };
  Vec3 eye = at + Vec3{ 0, std::sin(g_pitch), std::cos(g_pitch) } * dist + lens;
  // What the camera sees of the map, for the enemies there. High ground seems to lie further north.
  Hd2dRect seen{ cx + (side - 1) * half_w, cy, cx + (side + 1) * half_w, cy };
  for (float above : { -140.0f, 0.0f, 140.0f }) {
    const float north = reach(up, above), wide_there = half_w * (1 + north * std::cos(g_pitch) / dist);
    seen.y0 = std::min(seen.y0, cy - north), seen.x0 = std::min(seen.x0, cx - wide_there + side * half_w), seen.x1 = std::max(seen.x1, cx + wide_there + side * half_w);
  }
  seen.y1 = cy + low + 140;
  Hd2dFar_SetView(&seen);
  if (getenv("KAMERA")) printf("kam %d sub %d v %.1f %.1f f %.1f %.1f at %.1f %.1f %.1f d %.1f s %.3f u %.3f g %.1f win %.0f %.0f %.0f %.0f t %.2f\n", g_hd2d_dev_tick, s.map_version, s.view_x, s.view_y, s.focus_x, s.focus_y, at.x, at.y, at.z, dist, side, up, smooth_ground_, window_[0], window_[1], window_[2], window_[3], window_time_);
  Mat4 view = LookAt(eye, at + lens, { 0, 1, 0 });
  Mat4 vp = Mul(Perspective(kTanHalfFov, aspect, 40, 1600 * g_hd2d_dev_zoom, side, up), view);
  const Hd2dDrama &drama = g_hd2d_drama;
  if (drama.zoom > 1.001f && !s.warp && !s.nowhere) {  // closer to the boss, but never past the edge of the usual picture, and Link stays in it
    auto on_screen = [&](float x, float y, float h, float *sx, float *sy) {
      const float g = terrain_.GroundAt(x, y), px = x, py = Up(g, h), pz = y + g, w = vp.m[3] * px + vp.m[7] * py + vp.m[11] * pz + vp.m[15];
      *sx = (vp.m[0] * px + vp.m[4] * py + vp.m[8] * pz + vp.m[12]) / w, *sy = (vp.m[1] * px + vp.m[5] * py + vp.m[9] * pz + vp.m[13]) / w;
    };
    float bx, by, lx, ly;
    on_screen(drama.x, drama.y, 10, &bx, &by), on_screen(s.focus_x, s.focus_y, 10, &lx, &ly);
    const float free = 1 - 1 / drama.zoom, keep = 0.80f / drama.zoom;
    auto move = [&](float boss, float link) {
      float to = std::min(std::max(boss * drama.pull, -free), free);
      to = std::max(std::min(to, link + keep), link - keep);
      return std::min(std::max(to, -free), free);
    };
    const float to_x = move(bx, lx), to_y = move(by, ly);
    for (int k = 0; k < 16; k += 4) vp.m[k] = (vp.m[k] - to_x * vp.m[k + 3]) * drama.zoom, vp.m[k + 1] = (vp.m[k + 1] - to_y * vp.m[k + 3]) * drama.zoom;
  }
  if (drama.shake != 0 && !s.warp && !s.nowhere) {
    const float to_y = drama.shake / (kTanHalfFov * kDistance), to_x = 0.45f * to_y / aspect;
    for (int k = 0; k < 16; k += 4) vp.m[k] += to_x * vp.m[k + 3], vp.m[k + 1] += to_y * vp.m[k + 3];
  }
  if (s.shake_x || s.shake_y) {  // the earth quakes: all shakes and tilts a little, only the counters and texts stand still
    const float to_y = 1.4f * s.shake_y / (kTanHalfFov * kDistance), to_x = -1.4f * s.shake_x / (kTanHalfFov * kDistance * aspect), tilt = 0.0022f * s.shake_y;
    for (int k = 0; k < 16; k += 4) {
      const float x = vp.m[k], y = vp.m[k + 1], w = vp.m[k + 3];
      vp.m[k] = x + tilt * y / aspect + to_x * w, vp.m[k + 1] = y - tilt * x * aspect + to_y * w;
    }
  }
  Vec3 lc = at + Vec3{ 0, 0, -50 };
  day_ = s.indoors || s.nowhere ? DayLight{ { 1, 1, 1 }, 1, { kSunDir.x, kSunDir.y, kSunDir.z }, 1, 0 } : ClockRun(dt, s.story_night);
  if (s.indoors) ClockRun(dt, s.story_night);
  season_ = SeasonRun(dt);
  weather_ = WeatherRun(dt, s.story_night || (s.rain && !s.nowhere) ? kWeather_Away : s.indoors || s.nowhere ? kWeather_Inside : s.dark_world ? s.mood == kHd2dMood_DarkPeak || s.mood == kHd2dMood_Mire ? kWeather_Never : kWeather_Dark : Effects::Sands(s.focus_x, s.focus_y) ? kWeather_Never : kWeather_Outside, season_);
  if (s.indoors || s.nowhere) weather_ = {};
  if (s.indoors || s.nowhere || s.dark_world || s.story_night || s.rain) season_ = {};
  MoveThaws(s, dt, time);
  ice_ = std::min(std::max((season_.winter - 0.30f) / 0.4f, 0.0f), 1.0f), terrain_.Freeze(ice_ >= 0.5f && !Effects::Sands(s.focus_x, s.focus_y));
  if (Hd2d_Shows(kHd2dFx_Mood) && s.mood >= kHd2dMood_Palace && s.mood <= kHd2dMood_PalaceLast) {
    const auto look = Effects::Look(s.mood - kHd2dMood_Palace);
    day_.tint[0] = look.r, day_.tint[1] = look.g, day_.tint[2] = look.b;
  }
  if (weather_.dark > 0) {  // clouds: less light, less colour, hardly a shadow, and lanterns are lit
    const bool fog = s.mood == kHd2dMood_WoodsFog || s.mood == kHd2dMood_GroveFog;  // there it is dark enough
    const float d = weather_.dark * (1 - 0.45f * day_.evening) * (fog ? 0.35f : 1.0f);
    day_.tint[0] *= 1 - 0.40f * d, day_.tint[1] *= 1 - 0.33f * d, day_.tint[2] *= 1 - 0.22f * d;
    day_.colour *= 1 - 0.22f * d, day_.shadow *= 1 - 0.85f * weather_.dark, day_.evening = std::max(day_.evening, 0.65f * weather_.dark), day_.sparkle *= 1 - weather_.dark;
  }
  if (weather_.flash > 0) for (int k = 0; k < 3; k++) day_.tint[k] += weather_.flash * (k == 2 ? 0.62f : 0.50f);
  if (s.dark_world && !s.indoors) {  // it has its own colours and is dark enough already
    for (float &c : day_.tint) c = 1 + (c - 1) * 0.65f;
    day_.colour = 1 + (day_.colour - 1) * 0.65f;
  }
  if (drama.flash > 0) for (float &c : day_.tint) c *= 1 + 3 * drama.flash * drama.flash;
  Spell(s, time, std::min(dt, 0.05f));
  const Vec3 sun = Normalize({ day_.from[0], day_.from[1], day_.from[2] });
  const float lit = std::max(330.0f, reach(up, 0) + 60);  // the lower the camera, the further it sees
  Mat4 light = Mul(Ortho(lit, lit, 10, 1100), LookAt(lc + sun * 550, lc, { 0, 0, -1 }));
  Vec3 fwd = Normalize(at + lens - eye);
  float link_z = Dot(Vec3{ s.focus_x, Up(ground, 8), s.focus_y + ground } - eye, fwd);

  view_top_ = cy - std::max(520 * g_hd2d_dev_zoom, reach(up, -140)), view_bottom_ = cy + 300 * g_hd2d_dev_zoom;

  uint32_t gc = Rgba(s.cgram[0]);
  Vec3 grass = { (gc & 255) / 255.0f, (gc >> 8 & 255) / 255.0f, (gc >> 16 & 255) / 255.0f };

  // Without filters the scene has exactly the pixels of the window, nothing is scaled.
  // A spell needs many lights for a few seconds. On very large screens each pixel of the scene then is 2 x 2 of the screen,
  // a pixel of a figure still is made of whole ones.
  const bool coarse = grand_ && g_hd2d_prefs.sharp > 50 &&
                      (height >= 1400 || (height >= 1000 && std::round(height / (2 * kTanHalfFov * kDistance)) == 2 * std::round(height / 2 / (2 * kTanHalfFov * kDistance))));
  int rh = std::max((filters_ ? std::min(height, 1440) : height) * (coarse ? 50 : g_hd2d_prefs.sharp) / 100, 224), rw = rh == height ? width : (int)(rh * aspect + 0.5f);
  GatherLamps(s, time, dt);
  UploadSprites(s, vp, rw, rh);
  MoveRipples(std::min(dt, 0.05f));
  MoveTracks(s, std::min(dt, 0.05f));

  // 1. shadow map
  glEnable(GL_DEPTH_TEST), glDepthFunc(GL_LEQUAL), glDepthMask(GL_TRUE);
  glBindFramebuffer(GL_FRAMEBUFFER, shadow_fbo_), glViewport(0, 0, kShadowSize, kShadowSize);
  glClear(GL_DEPTH_BUFFER_BIT);
  shadow_sh_->Use(), shadow_sh_->Set("uDotted", terrain_.indoors() ? 1.0f : 0.0f), shadow_sh_->Set("uLight", light), shadow_sh_->Set("uGrass", grass);
  // The rocks behind the edge of the area belong to the next one, but their shadows fall in here all the same.
  float casts[4] = { shown[0], shown[1], shown[2], shown[3] };
  if (!s.indoors && !s.grove && !s.falls && !s.nowhere && !sky && !s.sky_end) casts[0] -= 280, casts[1] -= 280, casts[2] += 280, casts[3] += 280;
  shadow_sh_->Set("uArea", casts);
  DrawGeometry(*shadow_sh_);
  DrawKeyShadows();

  // 2. scene
  if (rw != scene_w_ || rh != scene_h_) {
    scene_w_ = rw, scene_h_ = rh;
    if (!scene_fbo_) {
      glGenFramebuffers(1, &scene_fbo_);
      scene_color_ = MakeTexture(GL_LINEAR), scene_aux_ = MakeTexture(GL_NEAREST), scene_depth_ = MakeTexture(GL_NEAREST);
    }
    glBindTexture(GL_TEXTURE_2D, scene_color_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, rw, rh, 0, GL_RGBA, GL_FLOAT, nullptr);
    glBindTexture(GL_TEXTURE_2D, scene_aux_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, rw, rh, 0, GL_RGBA, GL_FLOAT, nullptr);
    glBindTexture(GL_TEXTURE_2D, scene_depth_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH24_STENCIL8, rw, rh, 0, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8, nullptr);
    glBindFramebuffer(GL_FRAMEBUFFER, scene_fbo_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, scene_color_, 0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, scene_aux_, 0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_TEXTURE_2D, scene_depth_, 0);
    const GLenum bufs[2] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1 };
    glDrawBuffers(2, bufs);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
      fprintf(stderr, "hd2d: incomplete framebuffer\n");
  }
  float iris_at[2] = {};  // Link on the screen
  Vec3 fog = { 0.42f, 0.50f, 0.52f };
  glBindFramebuffer(GL_FRAMEBUFFER, scene_fbo_), glViewport(0, 0, rw, rh);
  float clear_color[4] = { 0, 0, 0, 1 };
  if (terrain_.Abyss() >= 0) {  // the chasm of Death Mountain has no lower end
    const uint32_t deep = ground_.map.CellColour(terrain_.Abyss());
    for (int k = 0; k < 3; k++) clear_color[k] = std::pow((deep >> (8 * k) & 255) / 255.0f, 2.2f);
  }
  if (s.nowhere) for (int k = 0; k < 3; k++) clear_color[k] = std::pow(s.nowhere_colour[k], 2.2f);
  const float clear_z[4] = { 1500, 0, 0, 0 }, one = 1;
  glClearBufferfv(GL_COLOR, 0, clear_color), glClearBufferfv(GL_COLOR, 1, clear_z), glClearBufferfv(GL_DEPTH, 0, &one), glClear(GL_STENCIL_BUFFER_BIT);
  // Its texels are as large as those of the original on this screen. The sun is seen beside the pyramid, left of the magic meter.
  const float dot = std::max(std::floor(rh / 224.0f + 0.25f), 1.0f), far_sky[4] = { std::floor(459 - 0.13f * rw / dot), 14, dot, s.sky_end > 0 ? s.sky_end : -1e6f };
  if (s.sky_end) {
    glDisable(GL_DEPTH_TEST), glBindVertexArray(empty_vao_), glColorMaski(1, GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    sky_sh_->Use(), sky_sh_->Set("uCover", 3), sky_sh_->Set("uFarSky", far_sky), sky_sh_->Set("uTop", (float)rh), sky_sh_->Set("uTint", Vec3{ day_.tint[0], day_.tint[1], day_.tint[2] }), BindTex(3, cover_tex_);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glColorMaski(1, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE), glEnable(GL_DEPTH_TEST);
  }
  scene_sh_->Use(), scene_sh_->Set("uFarSky", far_sky);
  scene_sh_->Set("uViewProj", vp), scene_sh_->Set("uView", view), scene_sh_->Set("uLight", light);
  const float floor[4] = { (float)s.floor_u, (float)s.floor_v, (float)s.floor_x, (float)s.floor_y };
  scene_sh_->Set("uFloor", floor), scene_sh_->Set("uFloorMoves", s.floor_moves ? 1.0f : 0.0f);
  scene_sh_->Set("uSunDir", sun), scene_sh_->Set("uSunPower", day_.shadow), scene_sh_->Set("uEye", eye), scene_sh_->Set("uTime", time);
  scene_sh_->Set("uSunColor", Vec3{ 1.42f, 1.22f, 0.92f });
  scene_sh_->Set("uSkyColor", Vec3{ 0.27f, 0.35f, 0.50f });
  scene_sh_->Set("uBounceColor", Vec3{ 0.15f, 0.16f, 0.15f });
  scene_sh_->Set("uLean", CardLean()), scene_sh_->Set("uTall", InTheAir()), scene_sh_->Set("uGrass", grass), scene_sh_->Set("uFog", fog);
  scene_sh_->Set("uFogStart", kDistance * 1.35f), scene_sh_->Set("uFogEnd", kDistance * 2.6f);
  scene_sh_->Set("uRefine", g_hd2d_prefs.refine);
  scene_sh_->Set("uPlain", Hd2dHeightMap() && s.indoors ? 1.0f : 0.0f);
  scene_sh_->Set("uFilters", filters_ ? 1.0f : 0.0f), scene_sh_->Set("uArea", shown);
  scene_sh_->Set("uShadow", 2), BindTex(2, shadow_tex_);
  scene_sh_->Set("uCover", 3);
  // Our own fog takes the place of the drawn one. Without the effects that one is back.
  const bool at_once = getenv("INSTANT") || s.white >= 1;  // nobody sees it
  const bool own_fog = Hd2d_Shows(kHd2dFx_Fog) && (s.mood == kHd2dMood_WoodsFog || s.mood == kHd2dMood_Skull || s.mood >= kHd2dMood_GroveFog);  // in the flash of the sword it is still there
  const bool moody = Hd2d_Shows(kHd2dFx_Mood);
  const bool spell = moody && (s.mood == kHd2dMood_WoodsFog || s.mood == kHd2dMood_GroveFog);
  const float dusk = !moody ? 0 : spell ? 1.0f : s.mood == kHd2dMood_Graves ? 0.75f : s.mood == kHd2dMood_Chapel ? 0.55f : 0;
  // On the way into the next area the light changes as slowly as the camera moves.
  drift_ = at_once || s.indoors ? 0 : s.crossing || (s.open_world && drift_mood_ != s.mood) ? 1.5f : std::max(drift_ - dt, 0.0f);
  drift_mood_ = s.mood;
  const float drift = std::min(dt, 0.05f) * 2.2f;
  auto toward = [&](float v, float to) { return v < to ? std::min(v + drift, to) : std::max(v - drift, to); };
  gloom_ = drift_ > 0 ? toward(gloom_, dusk) : at_once ? dusk : gloom_ < dusk ? std::min(gloom_ + std::min(dt, 0.05f) * 0.8f, dusk) : std::max(gloom_ - std::min(dt, 0.05f) * 3.0f, dusk);
  scene_sh_->Set("uGloom", gloom_);
  const float peak = !moody ? 0 : s.mood == kHd2dMood_Peak ? 1.0f : s.mood == kHd2dMood_DarkPeak ? -1.0f : 0;
  peak_ = drift_ > 0 ? toward(peak_, peak) : at_once || peak * peak_ < 0 || !peak ? peak : peak_ + (peak > 0 ? 1 : -1) * std::min(std::min(dt, 0.05f) * 0.8f, std::fabs(peak - peak_));
  const float climate = !moody ? 0 : s.mood == kHd2dMood_Desert ? 1.0f : s.mood == kHd2dMood_Swamp ? -1.0f : 0;
  air_ = drift_ > 0 ? toward(air_, climate) : at_once || climate * air_ < 0 || !climate ? climate : air_ + (climate > 0 ? 1 : -1) * std::min(std::min(dt, 0.05f) * 0.8f, std::fabs(climate - air_));
  const float wet = moody && s.mood == kHd2dMood_Meadow ? 1.0f : 0;
  meadow_ = drift_ > 0 ? toward(meadow_, wet) : at_once || !wet ? wet : std::min(meadow_ + std::min(dt, 0.05f) * 0.8f, wet);
  const bool lawn = g_hd2d_prefs.lawn && !s.indoors && !s.nowhere && s.mood != kHd2dMood_Peak && s.mood != kHd2dMood_DarkPeak;
  const bool open = !s.indoors && !s.nowhere && s.mood != kHd2dMood_Peak && s.mood != kHd2dMood_DarkPeak;
  scene_sh_->Set("uSandy", open ? (float)g_hd2d_prefs.sand : 0.0f), scene_sh_->Set("uDarkLand", s.dark_world ? 1.0f : 0.0f);
  scene_sh_->Set("uShort", lawn ? (float)g_hd2d_prefs.lawn : 0.0f), scene_sh_->Set("uLawn", s.dark_world ? Vec3{ 18 / 31.0f, 17 / 31.0f, 9 / 31.0f } : Vec3{ 9 / 31.0f, 19 / 31.0f, 9 / 31.0f });
  scene_sh_->Set("uSparkle", season_.winter > 0 ? day_.sparkle : 0.0f), scene_sh_->Set("uIce", ice_), scene_sh_->Set("uSeason", Vec3{ season_.spring, season_.autumn, season_.winter });
  scene_sh_->Set("uMeadow", meadow_), scene_sh_->Set("uAir", air_), scene_sh_->Set("uGust", Effects::Gust(time));
  const bool lightning = Hd2d_Shows(kHd2dFx_Weather);
  scene_sh_->Set("uPeak", peak_), scene_sh_->Set("uFlash", peak_ < 0 && lightning ? Effects::Flash(time) * -peak_ : 0.0f);
  const bool dark_land = moody && s.mood >= kHd2dMood_Skull && s.mood <= kHd2dMood_Dark;
  const int realm = dark_land ? s.mood : 0;
  if (realm_ != realm) {
    if (drift_ > 0) realm_old_ = realm_, old_mix_ = realm_mix_;
    realm_ = realm, realm_mix_ = 0;
  }
  old_mix_ = drift_ > 0 ? toward(old_mix_, 0) : 0;
  const float cast = !dark_land ? 0 : s.mood == kHd2dMood_Mire && !s.rain ? 0.45f : 1.0f;  // it clears up when the rain is over
  realm_mix_ = drift_ > 0 && dark_land ? toward(realm_mix_, cast) : at_once || !dark_land ? cast : realm_mix_ < cast ? std::min(realm_mix_ + std::min(dt, 0.05f) * 0.8f, cast) : std::max(realm_mix_ - std::min(dt, 0.05f) * 0.3f, cast);
  scene_sh_->Set("uRealm", dark_land ? (float)(realm_ - kHd2dMood_Skull + 1) : 0.0f), scene_sh_->Set("uRealmMix", realm_mix_);
  scene_sh_->Set("uRealmOld", old_mix_ > 0 && realm_old_ ? (float)(realm_old_ - kHd2dMood_Skull + 1) : 0.0f), scene_sh_->Set("uRealmOldMix", old_mix_);
  if (dark_land && lightning && s.mood == kHd2dMood_Pyramid) scene_sh_->Set("uFlash", Effects::Flash(time));
  // The drawing over everything and the rain come and go slowly on the open overworld.
  const bool slowly = s.open_world && !at_once;
  auto fade = [&](float now, float to) { return now + std::min(std::max(to - now, -std::min(dt, 0.05f) * 1.6f), std::min(dt, 0.05f) * 0.8f); };
  const uint32_t fixed = Rgba(s.cover_fixed);
  const bool covers = s.cover_on && !own_fog;
  cover_share_ = slowly ? fade(cover_share_, covers) : covers, rain_share_ = slowly ? fade(rain_share_, s.rain) : s.rain;
  if (covers || !cover_share_) cover_ = { !covers ? 0.0f : s.cover_dark ? -1.0f : s.cover_half ? 0.5f : 1.0f, (float)s.cover_x, (float)s.cover_y, { (fixed & 255) / 255.0f, (fixed >> 8 & 255) / 255.0f, (fixed >> 16 & 255) / 255.0f }, s.cover_figures != 0 };
  scene_sh_->Set("uCoverMix", cover_.mix), scene_sh_->Set("uCoverShare", cover_share_), scene_sh_->Set("uCoverFigures", cover_.figures ? 1.0f : 0.0f);
  scene_sh_->Set("uCoverAt", cover_.x, cover_.y), scene_sh_->Set("uRain", rain_share_);
  if (!Hd2d_Shows(kHd2dFx_Water) || terrain_.indoors()) wet_ = 0;
  else wet_ = !s.rain ? std::max(wet_ - std::min(dt, 0.05f) / 40, 0.0f) : at_once ? 1.0f : std::min(wet_ + std::min(dt, 0.05f) / 6, 1.0f);
  scene_sh_->Set("uWet", std::max(wet_, Hd2d_Shows(kHd2dFx_Water) ? weather_.wet : 0.0f) * (1 - ice_));
  scene_sh_->Set("uDrops", weather_.rain), scene_sh_->Set("uWind", weather_.wind);
  scene_sh_->Set("uNight", Vec3{ s.night[0], s.night[1], s.night[2] });
  scene_sh_->Set("uCoverBehind", s.cover_behind ? 1.0f : 0.0f);
  scene_sh_->Set("uCoverFixed", Vec3{ cover_.fixed[0], cover_.fixed[1], cover_.fixed[2] });
  {  // indoors that picture is as large as the room: in the rooms beyond it would only show up once more
    const float left = s.indoors ? (float)(s.x0 + s.rooms[0].x * 8) : -1e6f, top = s.indoors ? (float)(s.y0 + s.rooms[0].y * 8) : -1e6f, size = s.indoors ? 512.0f : 2e6f;
    const float box[4] = { left, top, left + size, top + size };
    scene_sh_->Set("uCoverBox", box);
  }
  scene_sh_->Set("uDark", !s.dark || !terrain_.indoors() ? 0.0f : s.lamp ? 2.0f : 1.0f);
  BindTex(3, s.cover_on || s.cover_behind || cover_share_ > 0 ? cover_tex_ : ground_.map.tex());
  {
    const Vec3 p{ s.focus_x, Up(ground, 10), s.focus_y + ground };
    const float w = Dot(p - eye, fwd), px = vp.m[0] * p.x + vp.m[4] * p.y + vp.m[8] * p.z + vp.m[12], py = vp.m[1] * p.x + vp.m[5] * p.y + vp.m[9] * p.z + vp.m[13];
    iris_at[0] = (px / w * 0.5f + 0.5f) * width, iris_at[1] = (py / w * 0.5f + 0.5f) * height;
    scene_sh_->Set("uWindow", Vec3{ (px / w * 0.5f + 0.5f) * rw, (py / w * 0.5f + 0.5f) * rh, 34 * rh / (2 * half_h) });
  }
  scene_sh_->Set("uLinkAt", Vec3{ s.focus_x, ground, s.focus_y }), scene_sh_->Set("uReveal", reveal_), scene_sh_->Set("uRoofed", terrain_.HedgeOver(s.focus_x, s.focus_y) != Terrain::kNothing ? 40.0f : 0.0f), scene_sh_->Set("uBelow", s.below && terrain_.UnderBridge(s.focus_x, s.focus_y - 4) ? 1.0f : 0.0f), scene_sh_->Set("uFront", 0.0f);
  SetLamps(*scene_sh_);
  MoveCloak(s, time, dt);
  DrawGeometry(*scene_sh_);
  if (shades_) {  // then the figures again, they lie over all of them
    shade_sh_->Use(), shade_sh_->Set("uSprites", 1), BindTex(1, sprite_tex_);
    glEnable(GL_DEPTH_TEST), glEnable(GL_BLEND), glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA), glDepthMask(GL_FALSE), glColorMaski(1, GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glBindVertexArray(spr_vao_), glDrawArrays(GL_TRIANGLES, spr_count_ - cloak_count_ - shades_, shades_);
    glDisable(GL_BLEND), glDepthFunc(GL_EQUAL);
    scene_sh_->Use(), scene_sh_->Set("uSouth", 0.0f), scene_sh_->Set("uFront", 0.0f), DrawSprites(true);
    glDepthFunc(GL_LEQUAL), glColorMaski(1, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE), glDepthMask(GL_TRUE);
  }
  if (ghosts_ > shades_) {
    scene_sh_->Use(), scene_sh_->Set("uSouth", 0.0f), scene_sh_->Set("uFront", 0.0f);
    glEnable(GL_DEPTH_TEST), glEnable(GL_BLEND), glBlendFunc(GL_ONE, GL_ONE), glDepthMask(GL_FALSE), glColorMaski(1, GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glBindVertexArray(spr_vao_), glDrawArrays(GL_TRIANGLES, spr_count_ - cloak_count_ - ghosts_, ghosts_ - shades_);
    glColorMaski(1, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE), glDisable(GL_BLEND), glDepthMask(GL_TRUE);
  }
  if (Hd2d_Shows(kHd2dFx_Water) && !s.nowhere) DrawMirror(vp, eye, fwd, time, rw, rh);
  if (rain_share_ > 0) DrawRain(vp, at, time, rw, rh, rain_share_);
  else if (weather_.rain > 0.01f) DrawRain(vp, at, time, rw, rh, weather_.rain * 1.1f, -0.10f - 0.50f * weather_.wind, 0.25f + 0.75f * std::min((day_.tint[0] + day_.tint[1] + day_.tint[2]) / 3, 1.2f));  // with the wind, like the leaves
  else if (filters_ && !s.dark && !s.nowhere) DrawMotes(vp, at, time, rh);
  if (s.falls) DrawSpray(s, vp, time, rw, rh);
  const Vec3 tint{ std::pow(day_.tint[0], 2.2f), std::pow(day_.tint[1], 2.2f), std::pow(day_.tint[2], 2.2f) };
  effects_.SetTint(tint);
  effects_.autumn_ = season_.autumn, effects_.winter_ = season_.winter;
  for (Effects *e : { &effects_, &season_air_ }) e->rain_ = weather_.rain, e->clouds_ = weather_.dark, e->wind_ = weather_.wind;
  if (Terrain::Treetop tree; s.bump && !bumped_ && terrain_.TreeBefore(s.focus_x, s.focus_y, s.bump - 1, &tree)) season_air_.Shed(tree, time);
  bumped_ = s.bump != 0;
  MoveBreath(s, time, dt), season_air_.eye_ = eye;
  if (effects_on_ && !s.nowhere) season_air_.SetTint(tint), season_air_.DrawSeason(s, terrain_, vp, at, time, rw, rh, filters_, shown, season_);
  if (effects_on_ && !s.nowhere) effects_.Draw(s, terrain_, vp, at, time, dt, rw, rh, filters_, shown);
  if (effects_on_) effects_.DrawSparks(terrain_, vp, time, std::min(dt, 0.05f), rw, rh, filters_);
  DrawSmoke(vp, eye, fwd, ground, time, rw, rh);
  glDisable(GL_BLEND), glDepthMask(GL_TRUE), glDisable(GL_DEPTH_TEST);

  const float glow_x = std::max(iris_at[0], width - iris_at[0]), glow_y = std::max(iris_at[1], height - iris_at[1]);
  const float glow[4] = { iris_at[0], iris_at[1], std::sqrt(glow_x * glow_x + glow_y * glow_y), s.opens ? 1.0f : 0.0f };
  if (s.warp) {
    const float to = (float)rh / height, ring[4] = { glow[0] * to, glow[1] * to, ((1 - s.white) * 1.5f - 0.25f) * glow[2] * to, s.opens ? 22.0f : 0.0f };
    DrawWarp(s, rw, rh, ring);
  }

  // 3. post processing
  glBindVertexArray(empty_vao_);
  const float lightest = std::max(day_.tint[0], std::max(day_.tint[1], day_.tint[2]));
  bloom_from_ = terrain_.indoors() ? 1.0f : 0.75f + 0.80f * std::pow(lightest, 2.2f);
  GLuint bloom = filters_ ? PostEffects(rw, rh, aspect, link_z) : scene_color_;

  glBindTexture(GL_TEXTURE_2D, scene_color_), glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, coarse && !filters_ ? GL_NEAREST : GL_LINEAR);
  final_sh_->Use();
  final_sh_->Set("uTex", 0), final_sh_->Set("uBloom", 1), final_sh_->Set("uHud", 2), final_sh_->Set("uFlat", 3);
  final_sh_->Set("uBrightness", s.brightness), final_sh_->Set("uMix", mix_ * mix_ * (3 - 2 * mix_));
  {
    const float cx = std::max(iris_at[0], width - iris_at[0]), cy = std::max(iris_at[1], height - iris_at[1]);
    final_sh_->Set("uIris", Vec3{ iris_at[0], iris_at[1], s.iris < 0 ? -1.0f : s.iris_px ? s.iris_px * 1.35f * std::max(std::round(height / (2 * kTanHalfFov * kDistance)), 1.0f) : s.iris * std::sqrt(cx * cx + cy * cy) });
  }
  final_sh_->Set("uWhite", s.warp ? s.white : -1.0f), final_sh_->Set("uGlow", glow);
  final_sh_->Set("uAspect", aspect), final_sh_->Set("uHudOn", s.hud_on || Hd2dSettings_Open() ? 1.0f : 0.0f), final_sh_->Set("uHudTop", Hd2dSettings_Open() ? 1000.0f : -1.0f - (float)(int16_t)(s.hud_y & 0x1ff ^ 0x100) + 256.0f);
  final_sh_->Set("uClockOn", clock_on_ ? 1.0f : 0.0f);
  final_sh_->Set("uSize", (float)width, (float)height);
  final_sh_->Set("uFlatAspect", (float)flat_w / flat_h);
  final_sh_->Set("uSharp", 4), final_sh_->Set("uAo", 5);
  BindTex(5, filters_ ? ao_.tex : scene_color_), BindTex(4, scene_color_), BindTex(3, flat_tex), BindTex(2, hud_tex_), BindTex(1, bloom), BindTex(0, filters_ ? dof_.tex : scene_color_);
  final_sh_->Set("uFilters", filters_ ? 1.0f : 0.0f), final_sh_->Set("uExposure", 0.88f), final_sh_->Set("uRefine", g_hd2d_prefs.refine);
  glBindFramebuffer(GL_FRAMEBUFFER, target), glViewport(0, 0, width, height);
  glDrawArrays(GL_TRIANGLES, 0, 3);
  glActiveTexture(GL_TEXTURE0), glBindVertexArray(0);
  return true;
}

Renderer g_renderer;

// What comes after the picture, and the original picture itself, see filters.h.
class Finish {
 public:
  static bool Wanted() { return g_hd2d_prefs.tv || g_hd2d_prefs.scan || g_hd2d_prefs.grey || g_hd2d_prefs.tube; }
  // Whoever draws, draws into this instead of the window.
  GLuint Begin(int w, int h) {
    whole_.Resize(w, h, GL_RGBA8);
    glBindFramebuffer(GL_FRAMEBUFFER, whole_.fbo);
    return whole_.fbo;
  }
  void Tv(GLuint target, int w, int h, float from_x, float from_y, float line) {
    if (!tv_) tv_ = new Shader(kScreenVs, kTvFs);
    const Hd2dPrefs &p = g_hd2d_prefs;
    tv_->Use(), tv_->Set("uTex", 0), tv_->Set("uSize", (float)w, (float)h), tv_->Set("uFrom", from_x, from_y), tv_->Set("uLine", line);
    GLuint from = whole_.tex;
    if (p.tv) {  // the signal carries no more than a few details for each dot, so it needs fewer pixels than the window
      const int sw = std::min(w, std::max((int)(w / line * 4), 256));
      signal_.Resize(sw, h, GL_RGBA8);
      Ready(signal_.fbo, 0, 0, sw, h);
      tv_->Set("uWide", (float)w / sw), tv_->Set("uSignal", p.tv), tv_->Set("uScan", 0), tv_->Set("uGrey", 0);
      tv_->Set("uSat", p.tune[0] / 10.0f), tv_->Set("uHue", p.tune[1] / 10.0f), tv_->Set("uContrast", p.tune[2] / 10.0f), tv_->Set("uLight", p.tune[3] / 10.0f), tv_->Set("uEdge", p.tune[4] / 10.0f);
      BindTex(0, from), glDrawArrays(GL_TRIANGLES, 0, 3);
      from = signal_.tex;
    }
    Ready(target, 0, 0, w, h);
    tv_->Set("uWide", 1.0f), tv_->Set("uSignal", 0), tv_->Set("uScan", p.tube ? 0 : p.scan), tv_->Set("uGrey", p.grey);
    BindTex(0, from), glDrawArrays(GL_TRIANGLES, 0, 3), glBindVertexArray(0);
  }
  // The finished picture (w x h, drawn after Begin) behind the glass of a tube, at x, y from the top left of the window.
  void Tube(GLuint target, int width, int height, int x, int y, int w, int h, float first, float line) {
    if (!tube_) tube_ = new Shader(kScreenVs, kTubeFs), beam_ = new Shader(kScreenVs, kBeamFs), spread_ = new Shader(kScreenVs, kSpreadFs);
    const Hd2dPrefs &p = g_hd2d_prefs;
    GLuint from = whole_.tex;
    if (p.tv || p.grey) shown_.Resize(w, h, GL_RGBA8), Tv(shown_.fbo, w, h, 0, first, line), from = shown_.tex;
    const int sw = std::max(w / 4, 1), sh = std::max(h / 4, 1);
    for (Target &t : light_) t.Resize(sw, sh, GL_RGBA16F);
    spread_->Use(), spread_->Set("uTex", 0);
    for (int i = 0; i < 3; i++) {
      Ready(light_[i & 1].fbo, 0, 0, sw, sh);
      const float far = std::max(line * 0.5f / 4, 1.0f);  // the blur grows with the dots
      spread_->Set("uSmall", i ? 0 : 1), spread_->Set("uStep", i == 0 ? 1.0f / w : i == 1 ? far / sw : 0.0f, i == 0 ? 1.0f / h : i == 2 ? far / sh : 0.0f);
      BindTex(0, i ? light_[~i & 1].tex : from), glDrawArrays(GL_TRIANGLES, 0, 3);
    }
    const float top = first - std::ceil(first / line) * line;  // the first line may begin above the picture
    lines_.Resize(std::max((int)std::ceil(w / line * 4), 1), (int)std::ceil((h - top) / line) + 2, GL_RGBA16F);
    Ready(lines_.fbo, 0, 0, lines_.w, lines_.h);
    beam_->Use(), beam_->Set("uTex", 0), beam_->Set("uRect", (float)w, (float)h), beam_->Set("uFirst", top), beam_->Set("uLine", line), beam_->Set("uSoft", p.tube_fine ? 0.22f : 0.38f);
    BindTex(0, from), glDrawArrays(GL_TRIANGLES, 0, 3);
    Ready(target, 0, 0, width, height);
    static const float kBend[4][2] = { {}, { 0, 0 }, { 0.030f, 0.055f }, { 0.070f, 0.120f } };
    const float gap = p.scan == 1 ? 0.4f : p.scan == 2 ? 0.7f : 1.0f, thin = std::min(std::max((line - 1.8f) / 1.5f, 0.0f), 1.0f);
    tube_->Use(), tube_->Set("uBeam", 0), tube_->Set("uSpread", 1), tube_->Set("uFine", p.tube_fine), tube_->Set("uSize", (float)width, (float)height);
    tube_->Set("uRectAt", (float)x, (float)y), tube_->Set("uRect", (float)w, (float)h), tube_->Set("uBend", kBend[p.tube & 3][0], kBend[p.tube & 3][1]);
    tube_->Set("uFirst", top), tube_->Set("uLine", line), tube_->Set("uGap", gap * thin), tube_->Set("uRound", h * (p.tube == 1 ? 0.02f : 0.045f));
    BindTex(1, light_[0].tex), BindTex(0, lines_.tex), glDrawArrays(GL_TRIANGLES, 0, 3), glBindVertexArray(0);
  }
  void Flat(GLuint tex, GLuint target, int x, int y, int w, int h) {
    if (!flat_) flat_ = new Shader(kScreenVs, kFlatFs);
    Ready(target, x, y, w, h);
    flat_->Use(), flat_->Set("uTex", 0), flat_->Set("uRefine", g_hd2d_prefs.refine);
    BindTex(0, tex), glDrawArrays(GL_TRIANGLES, 0, 3), glBindVertexArray(0);
  }
 private:
  void Ready(GLuint target, int x, int y, int w, int h) {
    if (!vao_) glGenVertexArrays(1, &vao_);
    glDisable(GL_BLEND), glDisable(GL_DEPTH_TEST), glDisable(GL_CULL_FACE), glDisable(GL_SCISSOR_TEST);
    glBindFramebuffer(GL_FRAMEBUFFER, target), glViewport(x, y, w, h), glBindVertexArray(vao_);
  }
  Shader *tv_ = nullptr, *flat_ = nullptr, *tube_ = nullptr, *spread_ = nullptr, *beam_ = nullptr;
  Target whole_, signal_, shown_, light_[2], lines_;
  GLuint vao_ = 0;
};
Finish g_finish;

#ifndef GL_TEXTURE_SWIZZLE_A
#define GL_TEXTURE_SWIZZLE_A 0x8E45
#endif
// The original picture carries no cover, for the filters it has to be solid.
void MakeSolid(GLuint tex) {
  if (g_hd2d_prefs.refine) BindTex(0, tex), glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_A, GL_ONE);
}

}  // namespace
}  // namespace hd2d

extern "C" bool Hd2d_Draw(unsigned flat_tex, int flat_w, int flat_h, unsigned target, int width, int height) {
  using namespace hd2d;
  MakeSolid(flat_tex);
  if (!Finish::Wanted() || width < 16 || height < 16) return g_renderer.Draw(flat_tex, flat_w, flat_h, target, width, height);
  const bool tube = g_hd2d_prefs.tube != 0;
  const int whole = width;
  if (tube && g_hd2d_prefs.tube_old) width = std::min(width, height * 4 / 3);
  if (!g_renderer.Draw(flat_tex, flat_w, flat_h, g_finish.Begin(width, height), width, height)) return false;
  // The lines are as high as the dots of the counters and texts and lie on them.
  const float dot = std::max(std::floor(height / 224.0f), 1.0f);
  if (tube) { g_finish.Tube(target, whole, height, (whole - width) / 2, 0, width, height, std::floor((height - 224 * dot) / 2), dot); return true; }
  g_finish.Tv(target, width, height, std::floor((width - 256 * dot) / 2), std::floor((height - 224 * dot) / 2), dot);
  return true;
}
extern "C" bool Hd2d_DrawFlat(unsigned flat_tex, int flat_h, unsigned target, int width, int height, int x, int y, int w, int h) {
  using namespace hd2d;
  if ((!Finish::Wanted() && !g_hd2d_prefs.refine) || w < 16 || h < 16) return false;
  MakeSolid(flat_tex);
  if (g_hd2d_prefs.tube) {  // the tube is as large as the picture
    g_finish.Flat(flat_tex, g_finish.Begin(w, h), 0, 0, w, h);
    g_finish.Tube(target, width, height, x, height - y - h, w, h, 0, (float)h / (flat_h >= 448 ? flat_h / 4 : flat_h));
    return true;
  }
  const GLuint to = Finish::Wanted() ? g_finish.Begin(width, height) : target;
  glBindFramebuffer(GL_FRAMEBUFFER, to), glDisable(GL_SCISSOR_TEST), glClearColor(0, 0, 0, 1), glClear(GL_COLOR_BUFFER_BIT);
  g_finish.Flat(flat_tex, to, x, y, w, h);
  if (Finish::Wanted()) g_finish.Tv(target, width, height, (float)x, (float)(height - y - h), (float)h / (flat_h >= 448 ? flat_h / 4 : flat_h));
  return true;
}
extern "C" void Hd2d_Prepare(const Hd2dScene *next) { hd2d::g_renderer.Prepare(*next); }
extern "C" bool Hd2d_Prepared(void) { return hd2d::g_renderer.Prepared(); }
extern "C" void Hd2d_TakePrepared(uint32_t version, bool) { hd2d::g_renderer.TakePrepared(version); }
extern "C" void Hd2d_Toggle(void) { hd2d::g_renderer.Toggle(); }
extern "C" void Hd2d_ToggleFilters(void) { hd2d::g_renderer.ToggleFilters(); }
extern "C" void Hd2d_SetEnabled(bool on, bool immediately) { hd2d::g_renderer.SetEnabled(on, immediately); }
extern "C" void Hd2d_DumpGround(const Hd2dScene *s, const char *path) {
  static hd2d::Terrain terrain;
  terrain.Build(*s);
  terrain.Dump(path);
  if (FILE *f = fopen(path, "ab")) fwrite(s->words, sizeof(s->words[0]), s->w * s->h, f), fclose(f);
}
extern "C" void Hd2dDev_Lintels(const Hd2dScene *s, int place) {  // every opening in a wall that covers who walks into it
  static hd2d::Terrain terrain;
  terrain.Build(*s);
  int last = -1;
  for (int y = 0; y < s->h; y++)
    for (int x = 1; x < s->w; x++) {
      hd2d::Spot at;
      const float wx = s->x0 + x * 8.0f, wy = s->y0 + y * 8.0f + 6;
      if (!terrain.LintelAt(*s, wx, wy, &at) || terrain.LintelAt(*s, wx, wy - 8, &at)) continue;
      terrain.LintelAt(*s, wx, wy, &at);
      float foot = wy;  // the last spot where he is covered
      hd2d::Spot more;
      while (terrain.LintelAt(*s, wx, foot + 1, &more)) foot++;
      const float g = terrain.GroundAt(wx, foot), z = foot - 13 + g;
      const float high = (at.y - g) * hd2d::kStretch * std::cos(hd2d::kUsualPitch) + (z - at.z) * std::sin(hd2d::kUsualPitch);
      printf("lintel %x at %d,%d (cell %d,%d): %.1f high in the picture, behind it", place, (int)wx, (int)foot, ((int)wx & 511) / 8, ((int)foot & 511) / 8, high), last = 1;
      for (int k = 0; k < 12 && y - k >= 0; k++) printf(" %02x", s->attr[(y - k) * s->w + x]);  // from the first covered row on to the north
      printf("\n");
    }
  (void)last;
}
extern "C" bool Hd2dDev_Rung(float x, float y) { return hd2d::g_renderer.Rung(x, y); }
extern "C" void Hd2d_ToggleEffects(void) { hd2d::g_renderer.ToggleEffects(); }
extern "C" float Hd2d_Winter(void) { return hd2d::g_renderer.Winter(); }
extern "C" bool Hd2d_IsOn(int what) { return what == 3 ? Hd2d_FpsOn() : hd2d::g_renderer.IsOn(what); }
extern "C" bool Hd2d_Shows(int fx) { return hd2d::g_renderer.IsOn(2) && !(g_hd2d_prefs.effects_off >> fx & 1); }
extern "C" void Hd2d_Switch(int what) {
  if (what == 0) Hd2d_Toggle(); else if (what == 1) Hd2d_ToggleFilters(); else if (what == 2) Hd2d_ToggleEffects(); else Hd2d_ToggleFps();
}

// For checks: builds all areas of a world and compares their ground where two of them know the same place. It should not
// matter from which side it is seen, else it changes when Link steps over the border.
extern "C" void Hd2dDev_Seams(int half) {
  using namespace hd2d;
  std::unique_ptr<Hd2dScene> s(new Hd2dScene());
  std::vector<std::unique_ptr<Terrain>> all(64);
  auto of = [](int x, int y) { return Seamless_AreaAt(x, y); };
  for (int a = 0; a < 64; a++) {
    if (of((a & 7) * 512, (a >> 3) * 512) != a) continue;
    Hd2dScene_CaptureAhead(s.get(), a);
    all[a].reset(new Terrain());
    all[a]->SetLeafPitch(41 * 3.14159f / 180), all[a]->Build(*s);
  }
  int places = 0, off = 0;
  for (int k = 0; k < 2; k++)
    for (int line = 64; line < 512; line += 64) {  // all places where he can cross
      int first = -1, seen = 0, worst = 0, worst_at = 0;
      float most = 0;
      for (int at = 0; at <= 512; at++) {
        int a = -1, b = -1, bad = 0, n = 0;
        float far = 0;
        if (at < 512) {
          const int x = k ? at : line, y = k ? line : at;
          a = of(x * 8 - !k, y * 8 - k), b = of(x * 8, y * 8);
          auto free = [&](int px, int py) { const uint8_t t = Overworld_GetTileAttributeAtLocation(px, py * 8); return t == 0 || t == 0x48 || t == 0x40; };
          bool open = a >= 0 && b >= 0 && a != b;
          for (int step = -2; step < 2 && open; step++) open = k ? free(x, y + step) && free(std::min(x + 1, 511), y + step) : free(x + step, y) && free(x + step, std::min(y + 1, 511));
          if (open) {
            const float d = all[b]->GroundAt(x * 8, y * 8) - all[a]->GroundAt(x * 8, y * 8);
            for (int v = std::max(y - 25, 0); v < std::min(y + 14, 512); v++)
              for (int u = std::max(x - 26, 0); u < std::min(x + 27, 512); u++) {
                const float e = std::fabs(all[b]->GroundAt(u * 8 + 4, v * 8 + 4) - all[a]->GroundAt(u * 8 + 4, v * 8 + 4) - d);
                n++, bad += e > 4, far = std::max(far, e);
              }
            places++, off += bad > 0;
          }
        }
        if (n) {
          if (first < 0) first = at, worst = 0, most = 0;
          seen = a << 8 | b, most = std::max(most, far);
          if (bad >= worst) worst = bad, worst_at = at;
        } else if (first >= 0) {
          if (worst) printf("%02x|%02x %s cells %d,%d to %d: %d of 2067 cells differ at %d, up to %.0f\n", half | seen >> 8, half | (seen & 255), k ? "south" : "east", k ? first : line, k ? line : first, at - 1, worst, worst_at, most);
          first = -1;
        }
      }
    }
  printf("%d of %d places have differences\n", off, places);
}

// For checks: notes every full Build and what has changed since the last one. Needs no picture.
extern "C" void Hd2dDev_Why(int frame, int module, int place) {
  using namespace hd2d;
  static Terrain t;
  static uint32_t version;
  static std::vector<uint16_t> words;
  static std::vector<uint8_t> attr, look, rooms;
  static int x0, y0, w, last = -1000;
  const Hd2dScene &s = *Hd2dScene_Capture();
  if (!s.valid || s.black || version == s.map_version) return;
  version = s.map_version;
  const int n = s.w * s.h;
  int changed = 0, kinds = 0, looks = 0, first = -1;
  const bool same = w == s.w && x0 == s.x0 && y0 == s.y0 && (int)words.size() == n;
  for (int i = 0; i < n && same; i++) {
    if (words[i] != s.words[i] || attr[i] != s.attr[i]) changed++, first = first < 0 ? i : first;
    kinds += attr[i] != s.attr[i], looks += look[i] != s.look[i];
  }
  const uint8_t *r = (const uint8_t *)s.rooms;
  const bool other_rooms = same && (rooms.size() != sizeof(Hd2dRoom) * s.num_rooms || memcmp(rooms.data(), r, rooms.size()));
  const bool group = other_rooms && rooms.size() == sizeof(Hd2dRoom) * s.num_rooms && (((Hd2dRoom *)rooms.data())->group != s.rooms[0].group || ((Hd2dRoom *)rooms.data())->group2 != s.rooms[0].group2);
  std::vector<std::pair<int, int>> ranges;
  const auto a = std::chrono::steady_clock::now();
  const bool quick = t.Clear(s, &ranges);
  if (!quick) t.Build(s);
  const double ms = std::chrono::duration<double>(std::chrono::steady_clock::now() - a).count() * 1000;
  printf("%s %d m%x.%d %s%x ms %.1f after %d %s cells %d attr %d look %d%s%s refused %d", quick ? "QUICK" : "BUILD", frame, module >> 8, module & 255, s.indoors ? "room" : "area", place, ms, frame - last, same ? "SAME" : "NEW", changed, kinds, looks, other_rooms ? " rooms" : "", group ? " group" : "", t.refused_);
  if (first >= 0) printf(" at %d,%d %x/%x -> %x/%x", first % s.w, first / s.w, words[first], attr[first], s.words[first], s.attr[first]);
  printf("\n");
  if (getenv("SUM")) {
    uint64_t sum = 0;
    for (const Vertex &q : t.vertices()) for (size_t k = 0; k < sizeof(q) / 4; k++) sum = sum * 1099511628211ull + ((const uint32_t *)&q)[k];
    fprintf(stderr, "%d %llx %zu\n", frame, (unsigned long long)sum, t.vertices().size());
  }
  last = frame, x0 = s.x0, y0 = s.y0, w = s.w;
  words.assign(s.words, s.words + n), attr.assign(s.attr, s.attr + n), look.assign(s.look, s.look + n), rooms.assign(r, r + sizeof(Hd2dRoom) * s.num_rooms);
}
