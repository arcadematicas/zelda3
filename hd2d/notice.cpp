// Small on-screen message after pressing the 3D or the filter key, the banner of
// an achievement that was unlocked, and the frame rate.
extern "C" {
#include "src/types.h"
#include "src/zelda_rtl.h"
}
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include "hd2d/hd2d.h"
#include "hd2d/language.h"
#include "hd2d/notice.h"
#include "hd2d/scene.h"
#include "hd2d/settings.h"
#include "hd2d/texts.h"

namespace hd2d {
void Text(unsigned *pixels, int width, int x0, int y0, const char *text, unsigned ink);
int TextWidth(const char *text);
namespace {

struct Glyph { char c; unsigned char rows[7]; };
const Glyph kFont[] = {
  { '3', { 0x1e, 0x01, 0x01, 0x0e, 0x01, 0x01, 0x1e } }, { 'D', { 0x1e, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1e } },
  { 'A', { 0x0e, 0x11, 0x11, 0x1f, 0x11, 0x11, 0x11 } }, { 'N', { 0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11 } },
  { 'U', { 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0e } }, { 'S', { 0x0f, 0x10, 0x10, 0x0e, 0x01, 0x01, 0x1e } },
  { 'R', { 0x1e, 0x11, 0x11, 0x1e, 0x14, 0x12, 0x11 } }, { 'E', { 0x1f, 0x10, 0x10, 0x1e, 0x10, 0x10, 0x1f } },
  { 'F', { 0x1f, 0x10, 0x10, 0x1e, 0x10, 0x10, 0x10 } }, { 'I', { 0x0e, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0e } },
  { 'L', { 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1f } }, { 'T', { 0x1f, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04 } },
  { 'C', { 0x0f, 0x10, 0x10, 0x10, 0x10, 0x10, 0x0f } }, { 'H', { 0x11, 0x11, 0x11, 0x1f, 0x11, 0x11, 0x11 } },
  { 'K', { 0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11 } },
  { '0', { 0x0e, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0e } }, { '1', { 0x04, 0x0c, 0x04, 0x04, 0x04, 0x04, 0x0e } },
  { '2', { 0x0e, 0x11, 0x01, 0x06, 0x08, 0x10, 0x1f } }, { '4', { 0x02, 0x06, 0x0a, 0x12, 0x1f, 0x02, 0x02 } },
  { '5', { 0x1f, 0x10, 0x1e, 0x01, 0x01, 0x11, 0x0e } }, { '6', { 0x06, 0x08, 0x10, 0x1e, 0x11, 0x11, 0x0e } },
  { '7', { 0x1f, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08 } }, { '8', { 0x0e, 0x11, 0x11, 0x0e, 0x11, 0x11, 0x0e } },
  { '9', { 0x0e, 0x11, 0x11, 0x0f, 0x01, 0x02, 0x0c } }, { 'M', { 0x11, 0x1b, 0x15, 0x15, 0x11, 0x11, 0x11 } },
  { 'P', { 0x1e, 0x11, 0x11, 0x1e, 0x10, 0x10, 0x10 } }, { 'X', { 0x11, 0x11, 0x0a, 0x04, 0x0a, 0x11, 0x11 } },
  { ':', { 0x00, 0x04, 0x04, 0x00, 0x04, 0x04, 0x00 } }, { '-', { 0x00, 0x00, 0x00, 0x0e, 0x00, 0x00, 0x00 } },
  { 'B', { 0x1e, 0x11, 0x11, 0x1e, 0x11, 0x11, 0x1e } },
  { 'G', { 0x0f, 0x10, 0x10, 0x17, 0x11, 0x11, 0x0f } },
  { 'J', { 0x07, 0x01, 0x01, 0x01, 0x01, 0x11, 0x0e } },
  { 'O', { 0x0e, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0e } },
  { 'Q', { 0x0e, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0d } },
  { 'V', { 0x11, 0x11, 0x11, 0x0a, 0x0a, 0x04, 0x04 } },
  { 'W', { 0x11, 0x11, 0x11, 0x15, 0x15, 0x1b, 0x11 } },
  { 'Y', { 0x11, 0x11, 0x0a, 0x04, 0x04, 0x04, 0x04 } },
  { 'Z', { 0x1f, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1f } },
  { '[', { 0x11, 0x00, 0x0e, 0x11, 0x1f, 0x11, 0x11 } },
  { '\\', { 0x11, 0x00, 0x0e, 0x11, 0x11, 0x11, 0x0e } },
  { ']', { 0x11, 0x00, 0x11, 0x11, 0x11, 0x11, 0x0e } },
  { '/', { 0x01, 0x01, 0x02, 0x04, 0x08, 0x10, 0x10 } },
  { '%', { 0x19, 0x19, 0x02, 0x04, 0x08, 0x13, 0x13 } },
  { '.', { 0x00, 0x00, 0x00, 0x00, 0x00, 0x0c, 0x0c } },
  { ',', { 0x00, 0x00, 0x00, 0x00, 0x0c, 0x04, 0x08 } },
  { '(', { 0x02, 0x04, 0x08, 0x08, 0x08, 0x04, 0x02 } },
  { ')', { 0x08, 0x04, 0x02, 0x02, 0x02, 0x04, 0x08 } },
  { '?', { 0x0e, 0x11, 0x01, 0x02, 0x04, 0x00, 0x04 } },
  { '+', { 0x00, 0x04, 0x04, 0x1f, 0x04, 0x04, 0x00 } },
  { '<', { 0x02, 0x04, 0x08, 0x10, 0x08, 0x04, 0x02 } },
  { '>', { 0x08, 0x04, 0x02, 0x01, 0x02, 0x04, 0x08 } },
  { '#', { 0x0a, 0x0a, 0x1f, 0x0a, 0x1f, 0x0a, 0x0a } },
  { '=', { 0x00, 0x00, 0x1f, 0x00, 0x1f, 0x00, 0x00 } },
  { ';', { 0x00, 0x0c, 0x0c, 0x00, 0x0c, 0x04, 0x08 } },
  { '\'', { 0x04, 0x04, 0x08, 0x00, 0x00, 0x00, 0x00 } },
  { '_', { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1f } },
  { '^', { 0x04, 0x0a, 0x11, 0x00, 0x00, 0x00, 0x00 } },
  { '`', { 0x08, 0x04, 0x02, 0x00, 0x00, 0x00, 0x00 } },
  { '*', { 0x00, 0x15, 0x0e, 0x1f, 0x0e, 0x15, 0x00 } },
  { '&', { 0x0c, 0x12, 0x14, 0x08, 0x15, 0x12, 0x0d } },
  { '!', { 0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04 } },
};

// The Cyrillic letters that are drawn like none of the Latin ones, and two of those.
struct Far { unsigned short code; unsigned char rows[7]; };
const Far kFar[] = {
  { 0x411, { 0x1f, 0x10, 0x10, 0x1e, 0x11, 0x11, 0x1e } }, { 0x413, { 0x1f, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10 } },
  { 0x414, { 0x06, 0x0a, 0x0a, 0x0a, 0x0a, 0x1f, 0x11 } }, { 0x416, { 0x15, 0x15, 0x0e, 0x04, 0x0e, 0x15, 0x15 } },
  { 0x417, { 0x0e, 0x11, 0x01, 0x06, 0x01, 0x11, 0x0e } }, { 0x418, { 0x11, 0x11, 0x13, 0x15, 0x19, 0x11, 0x11 } },
  { 0x41b, { 0x07, 0x09, 0x09, 0x09, 0x09, 0x09, 0x11 } }, { 0x41f, { 0x1f, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11 } },
  { 0x423, { 0x11, 0x11, 0x11, 0x0f, 0x01, 0x11, 0x0e } }, { 0x424, { 0x04, 0x0e, 0x15, 0x15, 0x15, 0x0e, 0x04 } },
  { 0x426, { 0x12, 0x12, 0x12, 0x12, 0x12, 0x1f, 0x01 } }, { 0x427, { 0x11, 0x11, 0x11, 0x0f, 0x01, 0x01, 0x01 } },
  { 0x428, { 0x15, 0x15, 0x15, 0x15, 0x15, 0x15, 0x1f } }, { 0x429, { 0x14, 0x14, 0x14, 0x14, 0x14, 0x1f, 0x01 } },
  { 0x42a, { 0x18, 0x08, 0x08, 0x0e, 0x09, 0x09, 0x0e } }, { 0x42b, { 0x11, 0x11, 0x11, 0x19, 0x15, 0x15, 0x19 } },
  { 0x42c, { 0x10, 0x10, 0x10, 0x1e, 0x11, 0x11, 0x1e } }, { 0x42d, { 0x0e, 0x11, 0x01, 0x07, 0x01, 0x11, 0x0e } },
  { 0x42e, { 0x12, 0x15, 0x15, 0x1d, 0x15, 0x15, 0x12 } }, { 0x42f, { 0x0f, 0x11, 0x11, 0x0f, 0x05, 0x09, 0x11 } },
  { 0x141, { 0x10, 0x10, 0x14, 0x18, 0x10, 0x10, 0x1f } }, { 0x152, { 0x0f, 0x14, 0x14, 0x17, 0x14, 0x14, 0x0f } },
};
// Cyrillic letters that look like Latin ones
const struct { unsigned short code; char as; } kAlike[] = {
  { 0x410, 'A' }, { 0x412, 'B' }, { 0x415, 'E' }, { 0x41a, 'K' }, { 0x41c, 'M' }, { 0x41d, 'H' }, { 0x41e, 'O' }, { 0x420, 'P' },
  { 0x421, 'C' }, { 0x422, 'T' }, { 0x425, 'X' },
};
// A mark above a letter (two rows) or below it (two rows).
enum Mark { kAcute, kGrave, kRoof, kDots, kWave, kDot, kCedilla, kTail };
const unsigned char kMarks[][2] = { { 0x02, 0x04 }, { 0x08, 0x04 }, { 0x04, 0x0a }, { 0x0a, 0x00 }, { 0x0d, 0x16 }, { 0x04, 0x00 }, { 0x04, 0x08 }, { 0x02, 0x03 } };
const struct { unsigned short code, on; Mark mark; } kMarked[] = {
  { 0xc0, 'A', kGrave }, { 0xc1, 'A', kAcute }, { 0xc2, 'A', kRoof }, { 0xc3, 'A', kWave }, { 0xc4, 'A', kDots }, { 0xc7, 'C', kCedilla },
  { 0xc8, 'E', kGrave }, { 0xc9, 'E', kAcute }, { 0xca, 'E', kRoof }, { 0xcb, 'E', kDots }, { 0xcc, 'I', kGrave }, { 0xcd, 'I', kAcute },
  { 0xce, 'I', kRoof }, { 0xcf, 'I', kDots }, { 0xd1, 'N', kWave }, { 0xd2, 'O', kGrave }, { 0xd3, 'O', kAcute }, { 0xd4, 'O', kRoof },
  { 0xd5, 'O', kWave }, { 0xd6, 'O', kDots }, { 0xd9, 'U', kGrave }, { 0xda, 'U', kAcute }, { 0xdb, 'U', kRoof }, { 0xdc, 'U', kDots },
  { 0x104, 'A', kTail }, { 0x106, 'C', kAcute }, { 0x118, 'E', kTail }, { 0x143, 'N', kAcute }, { 0x15a, 'S', kAcute },
  { 0x179, 'Z', kAcute }, { 0x17b, 'Z', kDot }, { 0x401, 'E', kDots }, { 0x419, 0x418, kRoof },
};
struct Wide { unsigned short code; unsigned char rows[8]; };
#include "hd2d/menu_font.h"

unsigned Next(const char *&text) {  // one letter of UTF-8
  const unsigned char first = (unsigned char)*text++;
  if (first < 0xc0) return first;
  const int more = first >= 0xf0 ? 3 : first >= 0xe0 ? 2 : 1;
  unsigned code = first & (0x3f >> more);
  for (int i = 0; i < more && (*text & 0xc0) == 0x80; i++) code = code << 6 | (*text++ & 0x3f);
  return code;
}
const unsigned char *Narrow(unsigned code) {  // the seven rows of a letter as narrow as the Latin ones
  for (auto &a : kAlike) if (a.code == code) code = (unsigned char)a.as;
  if (code < 128) { for (const Glyph &g : kFont) if ((unsigned char)g.c == code) return g.rows; }
  else for (const Far &f : kFar) if (f.code == code) return f.rows;
  return nullptr;
}
const Wide *Find(const Wide *table, size_t count, unsigned code) {
  const Wide *end = table + count, *at = std::lower_bound(table, end, code, [](const Wide &w, unsigned c) { return w.code < c; });
  return at != end && at->code == code ? at : nullptr;
}
const Wide *Broad(unsigned code) {  // the chosen language has its own shapes for some signs
  const Wide *ja = Find(kJa, sizeof(kJa) / sizeof(*kJa), code), *ko = Find(kKo, sizeof(kKo) / sizeof(*kKo), code), *zh = Find(kZh, sizeof(kZh) / sizeof(*kZh), code);
  const int language = g_hd2d_prefs.menu_language;
  if (language == kMenu_Ko && ko) return ko;
  if (language == kMenu_Zh && zh) return zh;
  return ja ? ja : ko ? ko : zh;
}
// Draws one letter and tells how far the next one is.
int Letter(unsigned *pixels, int width, int x0, int y0, unsigned code, unsigned ink) {
  auto row = [&](int y, unsigned bits, int wide) {
    for (int x = 0; x < wide; x++) if (bits >> (wide - 1 - x) & 1) pixels[(y0 + y) * width + x0 + x] = ink;
  };
  if (code >= 0x2000) {
    if (pixels) if (const Wide *w = Broad(code)) for (int y = 0; y < 8; y++) row(y - 1, w->rows[y], 8);
    return 8;
  }
  int mark = -1;
  for (auto &m : kMarked) if (m.code == code) code = m.on, mark = m.mark;
  if (pixels) {
    if (const unsigned char *rows = Narrow(code)) for (int y = 0; y < 7; y++) row(y, rows[y], 5);
    if (mark >= 0) for (int y = 0; y < 2; y++) row((mark >= kCedilla ? 7 : -2) + y, kMarks[mark][y], 5);
  }
  return 6;
}

std::chrono::steady_clock::time_point g_until;
bool g_on, g_filter, g_effects, g_hint;
char g_text[160];

// Frame rate: pictures really shown, counted for half a second, and the longest wait for one of them.
bool g_fps_on;
int g_pictures, g_fps, g_longest;
float g_wait;
std::chrono::steady_clock::time_point g_since, g_last;

void Box(unsigned *pixels, int width, int x0, int y0, const char *text, unsigned rim, unsigned ink) {
  const int w = TextWidth(text) + 7;
  for (int y = 0; y < 15; y++)
    for (int x = 0; x < w; x++) pixels[(y0 + y) * width + x0 + x] = x == 0 || y == 0 || x == w - 1 || y == 14 ? rim : 0xff101018u;
  Text(pixels, width, x0 + 4, y0 + 4, text, ink);
}

// The banner of an achievement: which glyph of the SNES font draws each
// character, in the font of each language of the game.
// Which glyph of the SNES font draws each ASCII character, per language, or -1.
// Glyphs past the width table of the font are left out (English EU has 102).
static const int8_t kAchAscii[kLanguage_Count][128] = {
  {  // us
     -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,
     -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,
     89,  62,  76,  -1,  -1,  -1,  -1,  81,  69,  70,  -1,  -1,  66,  64,  65,  -1,
     52,  53,  54,  55,  56,  57,  58,  59,  60,  61,  -1,  -1,  90,  -1,  68,  63,
     -1,   0,   1,   2,   3,   4,   5,   6,   7,   8,   9,  10,  11,  12,  13,  14,
     15,  16,  17,  18,  19,  20,  21,  22,  23,  24,  25,  -1,  -1,  -1,  -1,  -1,
     -1,  26,  27,  28,  29,  30,  31,  32,  33,  34,  35,  36,  37,  38,  39,  40,
     41,  42,  43,  44,  45,  46,  47,  48,  49,  50,  51,  -1,  -1,  -1,  -1,  -1
  },
  {  // de
     -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,
     -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,
     89,  62,  76,  -1,  -1,  -1,  -1,  81,  69,  70,  -1,  -1,  66,  64,  65,  -1,
     52,  53,  54,  55,  56,  57,  58,  59,  60,  61,  97,  -1,  -1,  -1,  68,  63,
     -1,   0,   1,   2,   3,   4,   5,   6,   7,   8,   9,  10,  11,  12,  13,  14,
     15,  16,  17,  18,  19,  20,  21,  22,  23,  24,  25,  -1,  -1,  -1,  -1,  -1,
     -1,  26,  27,  28,  29,  30,  31,  32,  33,  34,  35,  36,  37,  38,  39,  40,
     41,  42,  43,  44,  45,  46,  47,  48,  49,  50,  51,  -1,  -1,  -1,  -1,  -1
  },
  {  // fr
     -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,
     -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,
     89,  62,  76,  -1,  -1,  -1,  -1,  81,  69,  70,  -1,  -1,  66,  64,  65,  -1,
     52,  53,  54,  55,  56,  57,  58,  59,  60,  61,  97,  -1,  -1,  -1,  68,  63,
     -1,   0,   1,   2,   3,   4,   5,   6,   7,   8,   9,  10,  11,  12,  13,  14,
     15,  16,  17,  18,  19,  20,  21,  22,  23,  24,  25,  -1,  -1,  -1,  -1,  -1,
     -1,  26,  27,  28,  29,  30,  31,  32,  33,  34,  35,  36,  37,  38,  39,  40,
     41,  42,  43,  44,  45,  46,  47,  48,  49,  50,  51,  -1,  -1,  -1,  -1,  -1
  },
  {  // fr-c
     -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,
     -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,
     89,  62,  76,  -1,  -1,  -1,  -1,  81,  69,  70,  -1,  -1,  66,  64,  65,  -1,
     52,  53,  54,  55,  56,  57,  58,  59,  60,  61,  97,  -1,  -1,  -1,  68,  63,
     -1,   0,   1,   2,   3,   4,   5,   6,   7,   8,   9,  10,  11,  12,  13,  14,
     15,  16,  17,  18,  19,  20,  21,  22,  23,  24,  25,  -1,  -1,  -1,  -1,  -1,
     -1,  26,  27,  28,  29,  30,  31,  32,  33,  34,  35,  36,  37,  38,  39,  40,
     41,  42,  43,  44,  45,  46,  47,  48,  49,  50,  51,  -1,  -1,  -1,  -1,  -1
  },
  {  // en
     -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,
     -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,
     89,  62,  76,  -1,  -1,  -1,  -1,  81,  69,  70,  -1,  -1,  66,  64,  65,  -1,
     52,  53,  54,  55,  56,  57,  58,  59,  60,  61,  97,  -1,  -1,  -1,  68,  63,
     -1,   0,   1,   2,   3,   4,   5,   6,   7,   8,   9,  10,  11,  12,  13,  14,
     15,  16,  17,  18,  19,  20,  21,  22,  23,  24,  25,  -1,  -1,  -1,  -1,  -1,
     -1,  26,  27,  28,  29,  30,  31,  32,  33,  34,  35,  36,  37,  38,  39,  40,
     41,  42,  43,  44,  45,  46,  47,  48,  49,  50,  51,  -1,  -1,  -1,  -1,  -1
  },
  {  // es
     -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,
     -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,
     89,  62,  76,  -1,  -1,  -1,  -1,  -1,  69,  70,  -1,  -1,  66,  -1,  65,  -1,
     52,  53,  54,  55,  56,  57,  58,  59,  60,  61,  -1,  -1,  -1,  -1,  68,  63,
     -1,   0,   1,   2,   3,   4,   5,   6,   7,   8,   9,  10,  11,  12,  13,  14,
     15,  16,  17,  18,  19,  20,  21,  22,  -1,  24,  25,  -1,  -1,  -1,  -1,  -1,
     -1,  26,  27,  28,  29,  30,  31,  32,  33,  34,  35,  36,  37,  38,  39,  40,
     41,  42,  43,  44,  45,  46,  47,  -1,  49,  50,  51,  -1,  -1,  -1,  -1,  -1
  },
  {  // pl
     -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,
     -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,
     89,  62,  76,  -1,  -1,  -1,  -1,  -1,  69,  70,  -1,  -1,  66,  64,  65,  -1,
     52,  53,  54,  55,  56,  57,  58,  59,  60,  61,  -1,  -1,  -1,  -1,  -1,  63,
     -1,   0,   1,   2,   3,   4,   5,   6,   7,   8,   9,  10,  11,  12,  13,  14,
     15,  16,  17,  18,  19,  20,  21,  22,  23,  24,  25,  -1,  -1,  -1,  -1,  -1,
     -1,  26,  27,  28,  29,  30,  31,  32,  33,  34,  35,  36,  37,  38,  39,  40,
     41,  42,  43,  44,  45,  46,  47,  48,  49,  50,  51,  -1,  -1,  -1,  -1,  -1
  },
  {  // pt
     -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,
     -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,
     89,  62,  76,  -1,  -1,  -1,  -1,  81,  69,  70,  -1,  -1,  66,  64,  65,  -1,
     52,  53,  54,  55,  56,  57,  58,  59,  60,  61,  -1,  -1,  90,  -1,  68,  63,
     -1,   0,   1,   2,   3,   4,   5,   6,   7,   8,   9,  10,  11,  12,  13,  14,
     15,  16,  17,  18,  19,  20,  21,  22,  23,  24,  25,  -1,  -1,  -1,  -1,  -1,
     -1,  26,  27,  28,  29,  30,  31,  32,  33,  34,  35,  36,  37,  38,  39,  40,
     41,  42,  43,  44,  45,  46,  47,  48,  49,  50,  51,  -1,  -1,  -1,  -1,  -1
  },
  {  // redux
     -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,
     -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,
     89,  62,  76,  -1,  -1,  -1,  -1,  81,  69,  70,  -1,  -1,  66,  64,  65,  -1,
     52,  53,  54,  55,  56,  57,  58,  59,  60,  61,  -1,  -1,  90,  -1,  68,  63,
     -1,   0,   1,   2,   3,   4,   5,   6,   7,   8,   9,  10,  11,  12,  13,  14,
     15,  16,  17,  18,  19,  20,  21,  22,  23,  24,  25,  -1,  -1,  -1,  -1,  -1,
     -1,  26,  27,  28,  29,  30,  31,  32,  33,  34,  35,  36,  37,  38,  39,  40,
     41,  42,  43,  44,  45,  46,  47,  48,  49,  50,  51,  -1,  -1,  -1,  -1,  -1
  },
  {  // nl
     -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,
     -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,
     89,  62,  76,  -1,  -1,  -1,  -1,  81,  69,  70,  -1,  -1,  66,  64,  65,  -1,
     52,  53,  54,  55,  56,  57,  58,  59,  60,  61,  -1,  -1,  90,  -1,  68,  63,
     -1,   0,   1,   2,   3,   4,   5,   6,   7,   8,   9,  10,  11,  12,  13,  14,
     15,  16,  17,  18,  19,  20,  21,  22,  23,  24,  25,  -1,  -1,  -1,  -1,  -1,
     -1,  26,  27,  28,  29,  30,  31,  32,  33,  34,  35,  36,  37,  38,  39,  40,
     41,  42,  43,  44,  45,  46,  47,  48,  49,  50,  51,  -1,  -1,  -1,  -1,  -1
  },
  {  // sv
     -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,
     -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,
     89,  62,  76,  -1,  -1,  -1,  -1,  81,  69,  70,  -1,  -1,  66,  94,  65,  -1,
     52,  53,  54,  55,  56,  57,  58,  59,  60,  61,  -1,  -1,  90,  -1,  68,  63,
     -1,   0,   1,   2,   3,   4,   5,   6,   7,   8,   9,  10,  11,  12,  13,  -1,
     15,  16,  17,  18,  19,  20,  21,  22,  23,  24,  25,  -1,  -1,  -1,  -1,  -1,
     -1,  26,  27,  28,  29,  30,  31,  32,  33,  34,  35,  36,  37,  38,  39,  40,
     41,  42,  43,  44,  45,  46,  47,  48,  49,  50,  51,  -1,  -1,  -1,  -1,  -1
  }
};

// Characters past ASCII that each font can draw: {code point, glyph}; 0 ends.
static const uint16_t kAchExtraUs[] = { 0 };
static const uint16_t kAchExtraDe[] = { 246, 90, 252, 95, 223, 96, 232, 102, 233, 103, 234, 104, 224, 105, 249, 106, 231, 107, 196, 108, 214, 109, 220, 110, 228, 111, 0 };
static const uint16_t kAchExtraFr[] = { 246, 90, 252, 95, 244, 96, 232, 102, 233, 103, 234, 104, 224, 105, 249, 106, 231, 107, 226, 108, 251, 109, 238, 110, 228, 111, 0 };
static const uint16_t kAchExtraFrC[] = { 246, 90, 252, 95, 244, 96, 232, 102, 233, 103, 234, 104, 224, 105, 249, 106, 231, 107, 226, 108, 251, 109, 238, 110, 228, 111, 0 };
static const uint16_t kAchExtraEn[] = { 246, 90, 252, 95, 223, 96, 0 };
static const uint16_t kAchExtraEs[] = { 233, 23, 243, 48, 241, 71, 250, 72, 225, 73, 237, 81, 161, 96, 191, 97, 209, 98, 0 };
static const uint16_t kAchExtraPl[] = { 263, 67, 281, 79, 322, 80, 324, 81, 261, 87, 243, 91, 347, 92, 380, 93, 378, 94, 321, 95, 346, 96, 379, 97, 377, 98, 0 };
static const uint16_t kAchExtraPt[] = { 161, 96, 193, 98, 192, 99, 194, 100, 195, 101, 201, 102, 202, 103, 205, 104, 211, 105, 212, 106, 213, 107, 218, 108, 225, 109, 224, 110, 226, 111, 227, 112, 233, 113, 234, 114, 237, 115, 243, 116, 244, 117, 245, 118, 250, 119, 231, 120, 0 };
static const uint16_t kAchExtraRedux[] = { 0 };
static const uint16_t kAchExtraNl[] = { 0 };
static const uint16_t kAchExtraSv[] = { 214, 14, 229, 64, 228, 67, 246, 71, 197, 72, 196, 73, 8230, 97, 0 };
static const uint16_t *const kAchExtra[kLanguage_Count] = {
  kAchExtraUs, kAchExtraDe, kAchExtraFr, kAchExtraFrC, kAchExtraEn,
  kAchExtraEs, kAchExtraPl, kAchExtraPt, kAchExtraRedux, kAchExtraNl,
  kAchExtraSv,
};

// The letter without the accent for Latin-1 characters, or 0: the fallback
// of the font when the language has no glyph for the character.
static const uint8_t kAchPlain[128] = {  // index cp - 128
    0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
    0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
    0,  33,   0,   0,   0,   0,   0,   0,   0,   0,  97,   0,   0,   0,   0,   0,
    0,   0,   0,   0,   0,   0,   0,   0,   0,   0, 111,   0,   0,   0,   0,  63,
   65,  65,  65,  65,  65,  65,   0,  67,  69,  69,  69,  69,  73,  73,  73,  73,
    0,  78,  79,  79,  79,  79,  79,   0,   0,  85,  85,  85,  85,  89,   0,   0,
   97,  97,  97,  97,  97,  97,   0,  99, 101, 101, 101, 101, 105, 105, 105, 105,
    0, 110, 111, 111, 111, 111, 111,   0,   0, 117, 117, 117, 117, 121,   0, 121
};

// The achievement that was unlocked: its title, its points, and until when.
char g_ach_title[192];
int g_ach_points;
std::chrono::steady_clock::time_point g_ach_until;

// The next character of a UTF-8 string, and how many bytes it took.
unsigned AchChar(const char *&s, int *n) {
  const unsigned char *p = (const unsigned char *)s;
  unsigned c = p[0];
  if (c < 0x80) { *n = 1; return c; }
  if ((c & 0xe0) == 0xc0 && p[1]) { *n = 2; return ((c & 0x1f) << 6) | (p[1] & 0x3f); }
  if ((c & 0xf0) == 0xe0 && p[1] && p[2]) { *n = 3; return ((c & 0xf) << 12) | ((p[1] & 0x3f) << 6) | (p[2] & 0x3f); }
  if ((c & 0xf8) == 0xf0 && p[1] && p[2] && p[3]) { *n = 4; return ((c & 7) << 18) | ((p[1] & 0x3f) << 12) | ((p[2] & 0x3f) << 6) | (p[3] & 0x3f); }
  *n = 1; return '?';
}

// Looks up cp in the font of the dialogue of the language at the moment. Gives
// back the glyph and its width of 1 to 8 pixels; false when the font has no
// such character, and the 6 x 7 of the notices draws it instead.
bool AchFind(unsigned cp, int &glyph, int &width) {
  int lang = Hd2dLanguage_Now();
  if (lang < 0 || lang >= kLanguage_Count) lang = kLanguage_Usa;
  const uint8_t *data = FindIndexInMemblk(g_zenv.dialogue_font_blk, 0).ptr;
  const uint8_t *wide = FindIndexInMemblk(g_zenv.dialogue_font_blk, 1).ptr;
  if (!data || !wide) return false;
  int g = -1;
  if (cp < 128) {
    g = kAchAscii[lang][cp];
  } else {
    for (const uint16_t *e = kAchExtra[lang]; e[0]; e += 2)
      if (e[0] == cp) { g = e[1]; break; }
    if (g < 0 && cp < 256 && kAchPlain[cp - 128])
      return AchFind(kAchPlain[cp - 128], glyph, width);  // the letter without the accent
  }
  if (g < 0 || g >= 128) return false;
  width = wide[g];
  if (width == 0 || width > 8) return false;
  glyph = g;
  return true;
}

// One character of the title: the glyph of the font of the dialogue, or 0 for
// the 6 x 7 of the notices, and how many pixels it takes.
struct AchCell { unsigned cp; int glyph, w; };

// Draws the banner of the achievement in the middle of the picture: the header
// in the language of the menu, the points at the side, and the title in up to
// two lines, split at the spaces.
void AchBanner(unsigned *pixels, int width, int height, int red_shift) {
  auto colour = [&](unsigned r, unsigned g, unsigned b) { return 0xff000000u | r << red_shift | g << 8 | b << (16 - red_shift); };
  const unsigned fill = colour(0x18, 0x18, 0x20), rim = colour(0xd8, 0xa8, 0x30);
  const unsigned white = colour(0xf8, 0xf8, 0xf8), ink = colour(0xf8, 0xd8, 0x58), dark = 0xff000000u;
  const char *header = Hd2d_T("ERFOLG FREIGESCHALTET", "ACHIEVEMENT UNLOCKED");
  char points[16];
  snprintf(points, sizeof(points), "+%d", g_ach_points);

  AchCell cell[160];
  int ncell = 0;
  for (const char *s = g_ach_title; *s && ncell < 160;) {
    int k;
    unsigned cp = AchChar(s, &k);
    s += k;
    int glyph, w;
    if (AchFind(cp, glyph, w)) cell[ncell++] = { cp, glyph, w };
    else {
      char c = cp < 128 ? (char)cp : '?';
      if (c >= 'a' && c <= 'z') c -= 32;
      cell[ncell++] = { (unsigned char)c, 0, 6 };
    }
  }

  // At most two lines, split at the spaces; what does not fit is cut with dots.
  const int maxw = std::min(width - 28, 232);
  int a[2] = { 0, 0 }, b[2] = { 0, 0 }, bw[2] = { 0, 0 };
  int nl = 1, cut = false;
  for (int i = 0; i < ncell;) {
    int j = i, w = 0;
    while (j < ncell && cell[j].cp != ' ') { w += cell[j].w; j++; }
    int k = j;
    while (k < ncell && cell[k].cp == ' ') k++;
    int last = nl - 1;
    if (b[last] > a[last] && bw[last] + w > maxw) {
      if (nl < 2) {
        b[last] = i;
        while (b[last] > a[last] && cell[b[last] - 1].cp == ' ') b[last]--;
        nl++;
        last = nl - 1;
        a[last] = i;
      } else {
        cut = true;
        break;
      }
    }
    for (int t = i; t < k && bw[last] + cell[t].w <= maxw; t++) {
      b[last] = t + 1;
      bw[last] += cell[t].w;
    }
    i = k;
  }
  while (b[nl - 1] > a[nl - 1] && cell[b[nl - 1] - 1].cp == ' ') b[nl - 1]--;
  if (cut && ncell + 2 < 160) {
    int last = nl - 1;
    if (bw[last] + 12 <= maxw) {
      cell[ncell++] = { '.', 0, 6 }, cell[ncell++] = { '.', 0, 6 };
      b[last] = ncell, bw[last] += 12;
    } else if (bw[last] + 6 <= maxw) {
      cell[ncell++] = { '.', 0, 6 };
      b[last] = ncell, bw[last] += 6;
    }
  }

  // The box: as wide as the header with the points, or the longest line.
  int hw = (int)strlen(header) * 6 + 12 + (int)strlen(points) * 6;
  int tw = 0;
  for (int l = 0; l < nl; l++) tw = std::max(tw, bw[l]);
  int boxw = std::min(std::max(hw, tw) + 16, width - 4);
  int boxh = 8 + (nl + 1) * 17;
  if (boxw < 40 || boxh + 8 > height) return;
  const int x0 = (width - boxw) / 2, y0 = (height - boxh) / 2;
  for (int y = 0; y < boxh; y++)
    for (int x = 0; x < boxw; x++)
      pixels[(y0 + y) * width + x0 + x] = x == 0 || y == 0 || x == boxw - 1 || y == boxh - 1 ? rim : fill;
  for (int x = 4; x < boxw - 4; x++)
    pixels[(y0 + 15) * width + x0 + x] = colour(0x90, 0x70, 0x28);
  Text(pixels, width, x0 + 8, y0 + 4, header, white);
  Text(pixels, width, x0 + boxw - 8 - (int)strlen(points) * 6, y0 + 4, points, ink);

  // The title: 16 rows per glyph, bit 1 the bright face, bit 0 the outline.
  const uint8_t *data = FindIndexInMemblk(g_zenv.dialogue_font_blk, 0).ptr;
  for (int l = 0; l < nl && data; l++) {
    int x = x0 + 8, ytop = y0 + 4 + 17 * (l + 1);
    for (int t = a[l]; t < b[l]; t++) {
      const AchCell &c = cell[t];
      if (c.glyph) {
        const int r10 = (c.glyph & 0x70) * 2 + (c.glyph & 0xf);
        for (int row = 0; row < 16; row++) {
          const int off = row < 8 ? r10 * 16 + row * 2 : (r10 + 16) * 16 + (row - 8) * 2;
          const int d0 = data[off], d1 = data[off + 1];
          for (int col = 0; col < c.w; col++) {
            const int v = ((d0 >> (7 - col)) & 1) | (((d1 >> (7 - col)) & 1) << 1);
            if (v & 2) pixels[(ytop + row) * width + x + col] = white;
            else if (v) pixels[(ytop + row) * width + x + col] = dark;
          }
        }
        x += c.w;
      } else {
        for (const Glyph &g : kFont)
          if (g.c == c.cp)
            for (int i = 0; i < 35; i++)
              if (g.rows[i / 5] >> (4 - i % 5) & 1)
                pixels[(ytop + 6 + i / 5) * width + x + i % 5] = white;
        x += 6;
      }
    }
  }
}
}  // namespace

void ShowNotice(bool on) {
  g_on = on, g_filter = g_effects = g_hint = false, g_text[0] = 0;
  g_until = std::chrono::steady_clock::now() + std::chrono::milliseconds(2500);
}

void ShowFilterNotice(bool on) {
  ShowNotice(on);
  g_filter = true;
}

void ShowEffectNotice(bool on) {
  ShowNotice(on);
  g_effects = true;
}

void Text(unsigned *pixels, int width, int x0, int y0, const char *text, unsigned ink) {
  while (*text) x0 += Letter(pixels, width, x0, y0, Next(text), ink);
}
int TextWidth(const char *text) {
  int all = 0;
  while (*text) all += Letter(nullptr, 0, 0, 0, Next(text), 0);
  return all;
}

}  // namespace hd2d

extern "C" int Hd2dTextWidth(const char *text) { return hd2d::TextWidth(text); }
extern "C" void Hd2dText(unsigned *pixels, int width, int x, int y, const char *text, unsigned ink) { hd2d::Text(pixels, width, x, y, text, ink); }
extern "C" bool Hd2d_FpsOn(void) { return hd2d::g_fps_on; }
extern "C" void Hd2d_NoNotice(void) { hd2d::g_until = {}; hd2d::g_ach_until = {}; }
extern "C" void Hd2d_ShowText(const char *text) {
  hd2d::ShowNotice(true);
  hd2d::g_until = std::chrono::steady_clock::now() + std::chrono::milliseconds(2500);
  snprintf(hd2d::g_text, sizeof(hd2d::g_text), "%s", text);
}
extern "C" void Hd2d_ShowAchievement(const char *title, int points) {
  hd2d::g_ach_points = points;
  snprintf(hd2d::g_ach_title, sizeof(hd2d::g_ach_title), "%s", title);
  hd2d::g_ach_until = std::chrono::steady_clock::now() + std::chrono::milliseconds(5000);
}
extern "C" const char *Hd2d_TextShown(void) { return hd2d::g_text[0] && std::chrono::steady_clock::now() < hd2d::g_until ? hd2d::g_text : nullptr; }
extern "C" void Hd2d_ShowHint(void) {
  hd2d::g_hint = true, hd2d::g_text[0] = 0;
  hd2d::g_until = std::chrono::steady_clock::now() + std::chrono::seconds(6);
}
extern "C" void Hd2d_ToggleFps(void) {
  hd2d::g_fps_on = !hd2d::g_fps_on;
}

extern "C" void Hd2d_CountPicture(void) {
  using namespace hd2d;
  const auto now = std::chrono::steady_clock::now();
  g_wait = std::max(g_wait, std::chrono::duration<float, std::milli>(now - g_last).count());
  g_last = now, g_pictures++;
  const float past = std::chrono::duration<float>(now - g_since).count();
  if (past < 0.5f) return;
  // After a break (at the start, while the game was paused) the numbers mean nothing.
  if (past < 2) g_fps = std::min((int)(g_pictures / past + 0.5f), 999), g_longest = std::min((int)(g_wait + 0.5f), 999);
  g_since = now, g_pictures = 0, g_wait = 0;
}

extern "C" void Hd2d_DrawFps(unsigned *pixels, int width, int x, int y, int red_shift) {
  using namespace hd2d;
  if (!g_fps_on || width < 160) return;
  auto colour = [&](unsigned r, unsigned g, unsigned b) { return 0xff000000u | r << red_shift | g << 8 | b << (16 - red_shift); };
  char text[32];
  snprintf(text, sizeof(text), "%d FPS MAX %d MS", g_fps, g_longest);
  Box(pixels, width, x, y, text, colour(0xd8, 0xa8, 0x30), g_fps >= 57 ? colour(0x80, 0xf0, 0x80) : g_fps >= 45 ? colour(0xf8, 0xe0, 0x60) : colour(0xf8, 0x70, 0x60));
}

extern "C" void Hd2d_DrawNotice(unsigned *pixels, int width, int height, int red_shift) {
  using namespace hd2d;
  if (Hd2dSettings_Open()) { Hd2dSettings_Draw(pixels, width, height, red_shift); return; }
  // The banner of an achievement goes over the short notices of the keys.
  if (g_ach_title[0] && std::chrono::steady_clock::now() < g_ach_until && height >= 40 && width >= 160) {
    AchBanner(pixels, width, height, red_shift);
    return;
  }
  if (std::chrono::steady_clock::now() >= g_until || height < 40 || width < 160) return;
  const unsigned gold = 0xff000000u | 0xd8u << red_shift | 0xa8u << 8 | 0x30u << (16 - red_shift);
  const char *text = g_text[0] ? g_text : g_hint ? Hd2d_T("ESC: EINSTELLUNGEN", "ESC: SETTINGS") : g_effects ? g_on ? Hd2d_T("EFFEKTE: AN", "EFFECTS: ON") : Hd2d_T("EFFEKTE: AUS", "EFFECTS: OFF") :
    g_filter ? g_on ? Hd2d_T("LEUCHTEN: AN", "GLOW: ON") : Hd2d_T("LEUCHTEN: AUS", "GLOW: OFF") : g_on ? Hd2d_T("3D: AN", "3D: ON") : Hd2d_T("3D: AUS", "3D: OFF");
  Box(pixels, width, (width - TextWidth(text) - 7) / 2, height - 24, text, gold, 0xfff8f8f8u);
}
