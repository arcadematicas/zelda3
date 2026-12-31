#include <cstring>
#include "hd2d/terrain.h"
#include "hd2d/heights.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <map>

namespace hd2d {

namespace {

const float kCell = 8.0f;
const float kPi = 3.14159265358979323846f;  // M_PI is not part of the standard, Windows does not always have it
// Objects made out of their drawing, see hd2d/tools/models.py.
enum ModelKind : uint8_t { kSolid, kBall, kHill, kSheet, kBeam, kRound };
struct ModelPart { ModelKind kind; int x0, y0, x1, y1; float bulge; int skirt; float profile[6][2]; };
struct Model { const char *name; int w, h; uint32_t areas[4]; const uint16_t *tiles; const ModelPart *parts; int num_parts; int ground[6][2]; bool holes, bare; int place, side[3]; };  // bare: its upper left pixel shows the ground; place: found by its place in the world, not by its tiles, -1: no
#include "hd2d/models.h"

const float kCliffSlope = 0.65f;   // part of a cliff's map rows that turns into height, the rest into depth
const float kRoofSlope = 4.0f;     // height gained per roof cell, hip roof
const int kRoofSlopeCells = 2;     // as far from the border as the bend in the drawings
const float kDomeHeight = 15.0f, kDomeRadius = 4.0f;

bool IsLiftable(uint8_t a) { return a >= 0x50 && a <= 0x57; }
// Width of a stone in cells, 0 for everything else.
int StoneSize(uint8_t a) { return a == 0x55 || a == 0x56 ? 4 : a == 0x52 || a == 0x53 ? 2 : 0; }

// Stones are drawn from above: a flat top and eight facets down to the ground.
// Corners of the foot and of the top in pixels of the drawing, clockwise from the
// left end of the back edge.
struct StoneShape { float height, foot[8][2], top[8][2]; };
const StoneShape kBigStone = { 9.5f,
  { { 6, 0 }, { 26, 0 }, { 32, 6 }, { 32, 26 }, { 26, 32 }, { 6, 32 }, { 0, 26 }, { 0, 6 } },
  { { 10, 5.5f }, { 22, 5.5f }, { 25.5f, 9 }, { 25.5f, 23 }, { 22, 26.5f }, { 10, 26.5f }, { 6.5f, 23 }, { 6.5f, 9 } } };
const StoneShape kSmallStone = { 6,
  { { 4, 1 }, { 12, 1 }, { 16, 5 }, { 16, 12 }, { 12, 16 }, { 4, 16 }, { 0, 12 }, { 0, 5 } },
  { { 6, 3 }, { 10, 3 }, { 12, 5 }, { 12, 9 }, { 10, 11 }, { 6, 11 }, { 4, 9 }, { 4, 5 } } };
// Zora's waterfall: the height of the lake in the north, and how far the water falls each time.
const int kLake = -2, kFall = 16;

bool IsSouthLedge(uint8_t a) { return a == 0x29 || a == 0x2d || a == 0x2f; }
// Edges of cliffs that face east, west or north. A front never continues there.
bool IsOtherEdge(uint8_t a) { return a == 0x12 || a == 0x13 || a == 0x1a || a == 0x1b || a == 0x28 || a == 0x2a || a == 0x2b || a == 0x2c || a == 0x2e; }
bool IsCliffBody(uint8_t a) {
  return a == 0x01 || a == 0x02 || a == 0x03 || a == 0x43 || (a >= 0x10 && a <= 0x1b) || (a >= 0x28 && a <= 0x2f);
}

// All bridges of the two worlds, in cells of the overworld. Whatever is drawn in there
// (planks, ropes, parapets) lies in one plane between the ground at both ends.
struct Bridge { bool dark_world, across; int x0, y0, x1, y1, parapet; };  // parapet: last row of the stone one, if there is one
const Bridge kBridges[] = {
  { false, true, 232, 10, 265, 14 },   // Death Mountain, west
  { false, true, 342, 24, 373, 28 },   // Death Mountain, east
  { false, true, 342, 90, 369, 98 },   // Death Mountain, the broken one
  { false, true, 348, 214, 365, 222 }, // wooden bridge over the river
  { false, false, 248, 284, 263, 303, 303 },  // Hyrule Castle
  { false, false, 348, 344, 361, 366, 365 },  // stone bridge over the river
  { true, true, 230, 10, 267, 14 },
  { true, true, 340, 24, 375, 28 },
};

// Walls at the border of an area that climb, while the area behind them lies lower. Seen from
// this side nothing is known about what is behind: corner of the area, cells to ignore, columns of the wall.
struct Behind { int area_x, area_y, x0, y0, x1, y1, left, right; };
const Behind kBehind[] = {  // so far only northern walls
  { 448, 384, 440, 336, 511, 383, 448, 512 },  // the ice cave
  { 192, 128, 192, 80, 215, 127, 192, 211 },  // rock west of the sanctuary
};

// Heights set by hand for one of the two worlds, unpacked.
const std::vector<uint8_t> &HeightMap(bool dark_world) {
  static std::vector<uint8_t> maps[2];
  std::vector<uint8_t> &m = maps[dark_world];
  if (m.empty()) {
    const uint8_t *p = dark_world ? kHeights1 : kHeights0;
    size_t size = dark_world ? sizeof(kHeights1) : sizeof(kHeights0);
    for (size_t i = 0; i + 1 < size; i += 2) m.insert(m.end(), p[i + 1], p[i]);
    m.resize(512 * 512, kHeightNone);
  }
  return m;
}

}  // namespace

void Terrain::Classify(const Hd2dScene &s) {
  const int n = w_ * h_;
  kind_.assign(n, kFlat);
  attr_.assign(s.attr, s.attr + n);
  from_.assign(s.from, s.from + n);
  for (int i = 0; i < n; i++) {
    // Stars in the depth of Death Mountain and the sky around its dark twin block the way, but nothing stands there.
    int x = from_[i] % 512, y = from_[i] / 512, tile = s.words[i] & 0x3ff;
    if (from_[i] < 0 || x < 192 || y >= 128) continue;
    if (s.dark_world ? y < 64 && (tile == 0x165 || tile == 0x175 || (tile >= 0x1c6 && tile <= 0x1d4)) : y >= 64 ? tile == 0x1c0 || tile == 0x1c1 : tile >= 0x1c5 && tile <= 0x1df) attr_[i] = 0;
  }
  depth_.assign(n, 0), depth_edge_.assign(n, 0);
  bool any = false;
  for (int i = 0; i < n; i++) {
    const int x = from_[i] % 512, y = from_[i] / 512, tile = s.words[i] & 0x3ff;
    if (from_[i] < 0 || x < 192 || y >= 128) continue;
    if (y >= 64) depth_[i] = tile == 0x1ff || tile == 0x1c0 || tile == 0x1c1 || (s.dark_world && (tile == 0x16e || tile == 0x16f || tile == 0x17a || (tile >= 0x17d && tile <= 0x17f))) ? 2 : 0;
    else if (s.dark_world) depth_[i] = tile == 0x12c || tile == 0x12d || tile == 0x13c || tile == 0x13d || tile == 0x165 || tile == 0x175 || (tile >= 0x1c6 && tile <= 0x1d4);
    else depth_[i] = tile == 0x16f || tile == 0x17f || tile == 0x1e3 || (tile >= 0x1c5 && tile <= 0x1df);
    any |= depth_[i] != 0;
  }
  for (int i = 0; i < n && any; i++) {
    int count = 0;
    for (int k = 0; k < 25; k++) {
      const int x = std::min(std::max(i % w_ + k % 5 - 2, 0), w_ - 1), y = std::min(std::max(i / w_ + k / 5 - 2, 0), h_ - 1);
      count += depth_[I(x, y)] != 0;
    }
    depth_edge_[i] = std::min(std::max(count / 25.0f * 1.7f - 0.45f, 0.0f), 1.0f);
  }
  shore_.assign(n, 0), icy_.assign(n, 0), shallows_ = false;
  // The dark strip and the foam along a shore block the way like the rock above them, and so do
  // posts in the water. They are drawn on the water though, and lie as flat as the rest of it.
  for (int i = 0; i < n; i++) {
    const int x = from_[i] % 512, y = from_[i] / 512, tile = s.words[i] & 0x3ff, a = attr_[i];
    if (!s.falls && (from_[i] < 0 || (x >= 192 && x < 448 && y < 128) || (x >= 192 && y < 64))) continue;  // sky and stars of Death Mountain
    const bool shore = tile == 0x1c0 || tile == 0x1c1 || tile == 0x1c2 || tile == 0x1ce || tile == 0x1d2 || tile == 0x1d4;
    const bool post = tile == 0x1cf || tile == 0x1e1 || tile == 0x1e2 || tile == 0x1f1;
    const bool splash = tile == 0x1cd && a == 0x02;  // where a waterfall meets the water below it
    if (splash || (shore && (a <= 0x02 || (a >= 0x10 && a <= 0x13) || (a >= 0x18 && a <= 0x1b))) || (post && a == 0x02)) attr_[i] = 0x08, shore_[i] = 1;
  }
  if (s.falls) {
    // One swims up to the drawn edge here, so its cells count as water though half of them is lawn. They belong to the
    // land, which stays level up to that edge. Water plants, away from any land, do not.
    auto green = [&](int i) {
      const uint16_t word = s.words[i], *tile = s.vram + s.bg_tile_addr + (word & 0x3ff) * 16;
      int count = 0;
      for (int k = 0; k < 64; k++) {
        const uint16_t a = tile[k >> 3], b = tile[(k >> 3) + 8];
        const int c = (a >> (k & 7) & 1) | (a >> ((k & 7) + 8) & 1) << 1 | (b >> (k & 7) & 1) << 2 | (b >> ((k & 7) + 8) & 1) << 3;
        const int rgb = c ? s.full_colours[(word >> 10 & 7) * 16 + c] : 9 | 19 << 5 | 9 << 10;
        count += (rgb >> 5 & 31) > (rgb >> 10 & 31) + 3 && (rgb >> 5 & 31) > (rgb & 31) + 3;
      }
      return count;
    };
    std::vector<int> land;
    for (int y = 1; y < h_ - 1; y++)
      for (int x = 1; x < w_ - 1; x++) {
        const int i = I(x, y);
        if ((attr_[i] != 0x08 && attr_[i] != 0x09) || shore_[i] || !green(i)) continue;
        bool beside = false;
        for (int k = 0; k < 9; k++) beside |= attr_[i + (k / 3 - 1) * w_ + k % 3 - 1] == 0x00 || attr_[i + (k / 3 - 1) * w_ + k % 3 - 1] == 0x48;
        if (beside) land.push_back(i);
      }
    for (int i : land) attr_[i] = 0x00;
    // Water plants of a few cells float.
    std::vector<uint8_t> done(n, 0);
    for (int i = 0; i < n; i++) {
      if (done[i] || attr_[i] == 0x08 || attr_[i] == 0x09) continue;
      std::vector<int> all(1, i);
      done[i] = 1;
      for (size_t k = 0; k < all.size(); k++) {
        const int c = all[k], x = c % w_, y = c / w_;
        for (int d : { x > 0 ? c - 1 : c, x + 1 < w_ ? c + 1 : c, y > 0 ? c - w_ : c, y + 1 < h_ ? c + w_ : c })
          if (!done[d] && attr_[d] != 0x08 && attr_[d] != 0x09) done[d] = 1, all.push_back(d);
      }
      if (all.size() <= 9) {
        bool shallow = false;
        for (int c : all) shallow |= (c % w_ > 0 && attr_[c - 1] == 0x09) || (c % w_ + 1 < w_ && attr_[c + 1] == 0x09);
        for (int c : all) attr_[c] = shallow ? 0x09 : 0x08;
      }
    }
  }
  FindProps(s), FindLitter(s);

  for (int i = 0; i < n; i++) {
    uint8_t a = attr_[i];
    if (a == 0x08 || a == 0x09)
      kind_[i] = kWater;
    else if (a == 0x22 || (a >= 0x1d && a <= 0x1f))
      kind_[i] = kStairs;
    else if (a == 0x02 || a == 0x27 || a == 0x26 || a == 0x42 || a == 0x44 || a == 0x46 || IsLiftable(a))
      kind_[i] = kFace;
    else if (a == 0x01 || a == 0x03 || a == 0x43)
      kind_[i] = kTop;
  }

  FindRuins(s);
  for (int i = 0; i < n; i++)
    if (ruin_[i]) kind_[i] = kFlat;
  for (int i = 0; i < n; i++)  // whatever is left of the plants in the swamp of evil, while its entrance opens
    if (s.dark_world && from_[i] >= 384 * 512 && from_[i] % 512 < 128 && (attr_[i] == 0x02 || attr_[i] == 0x42) && (s.words[i] >> 10 & 7) == 6 && (s.words[i] & 0x3ff) >= 0x100 && (s.words[i] & 0x3ff) < 0x180) kind_[i] = kFlat;
    else if (s.dark_world && from_[i] >= 414 * 512 && from_[i] < 436 * 512 && from_[i] % 512 >= 30 && from_[i] % 512 < 46 && attr_[i] != kHd2dAttr_Prop && (s.words[i] >> 10 & 7) == 2) kind_[i] = kFlat;  // the border of the place in front of it

  // Large thickets (Lost Woods) are solid but drawn as ground: too deep to be a wall.
  std::vector<int> stack, patch;
  std::vector<uint8_t> seen(n, 0);
  auto flood = [&](int start, auto &&inside) {
    stack.assign(1, start), patch.clear(), seen[start] = 1;
    while (!stack.empty()) {
      int c = stack.back(), x = c % w_, y = c / w_;
      stack.pop_back(), patch.push_back(c);
      const int nb[4] = { x > 0 ? c - 1 : -1, x < w_ - 1 ? c + 1 : -1, y > 0 ? c - w_ : -1, y < h_ - 1 ? c + w_ : -1 };
      for (int d : nb)
        if (d >= 0 && !seen[d] && inside(d)) seen[d] = 1, stack.push_back(d);
    }
  };
  auto thicket = [&](int c) { return (attr_[c] == 0x02 || attr_[c] == 0x42) && !(s.words[c] & 0x2000); };
  for (int i = 0; i < n; i++) {
    if (seen[i] || !thicket(i)) continue;
    flood(i, thicket);
    int deepest = 0;
    for (int c : patch) {
      int d = 0;
      while (d < 8 && c + d * w_ < n && thicket(c + d * w_)) d++;
      deepest = std::max(deepest, d);
    }
    if (deepest >= 7)
      for (int c : patch) kind_[c] = kFlat;
  }
  // Small ones as well. The woods have nothing but thickets, trees and hollow logs.
  static const uint16_t kThicket[] = { 0x100, 0x103, 0x110, 0x111, 0x112, 0x113, 0x120, 0x121, 0x124, 0x125, 0x12a, 0x12b, 0x130, 0x131, 0x134, 0x135, 0x13c };
  for (int i = 0; i < n; i++)
    if (InWoods(i) && thicket(i) && std::find(std::begin(kThicket), std::end(kThicket), s.words[i] & 0x3ff) != std::end(kThicket)) kind_[i] = kFlat;
  // Little trees have walkable cells in the middle of their leaves.
  auto leaf = [&](int c) { return (kind_[c] == kFace || kind_[c] == kTop) && !IsLiftable(attr_[c]) && !(s.words[c] & 0x2000); };
  std::vector<int> enclosed;
  for (int y = 2; y < h_ - 2; y++) {
    for (int x = 2; x < w_ - 2; x++) {
      int i = I(x, y);
      if (kind_[i] == kFlat && attr_[i] == 0x00 && !(s.words[i] & 0x2000) && (leaf(i - 1) || leaf(i - 2)) && (leaf(i + 1) || leaf(i + 2)) &&
          (leaf(i - w_) || leaf(i - 2 * w_)) && (leaf(i + w_) || leaf(i + 2 * w_)))
        enclosed.push_back(i);
    }
  }
  for (int i : enclosed) kind_[i] = kTop;
  std::fill(seen.begin(), seen.end(), 0);
  for (int i : enclosed) {
    if (seen[i]) continue;
    flood(i, leaf);
    if (patch.size() <= 40)
      for (int c : patch) kind_[c] = kFace;  // one upright card
  }

  // Cells drawn above Link are roofs or tree tops. A connected patch with
  // hookshot targets (0x27) in it is a tree.
  patch_.assign(n, -1), patches_.clear();
  std::fill(seen.begin(), seen.end(), 0);
  // The ground over a cave is drawn above Link too, so that he vanishes below it. The same tiles lie elsewhere as ground.
  std::vector<int> plain(1024, 0), over(1024, 0);
  for (int i = 0; i < n; i++)
    if (attr_[i] == 0x00) (s.words[i] & 0x2000 ? over : plain)[s.words[i] & 0x3ff]++;
  auto high = [&](int c) {
    const int t = s.words[c] & 0x3ff;
    return (s.words[c] & 0x2000) != 0 && attr_[c] != kHd2dAttr_Prop && !(attr_[c] == 0x00 && plain[t] >= n / 400 && plain[t] > 4 * over[t]);
  };
  forest_.assign(n, 0);
  if (s.falls)  // woods, see FindForest
    for (int i = 0; i < n; i++)
      if (high(i)) forest_[i] = seen[i] = 1, kind_[i] = kFlat, attr_[i] = 0;
  // Beyond the southern edge it goes on. Nobody sees its ground there, only the tops of its trees.
  if (s.falls)
    for (int i = (h_ - kHd2dMargin) * w_; i < n; i++) forest_[i] = forest_[(h_ - kHd2dMargin - 1) * w_ + i % w_];
  std::vector<std::pair<std::vector<int>, bool>> tops;
  for (int i = 0; i < n; i++) {
    if (seen[i] || !high(i)) continue;
    flood(i, high);
    int tree_palettes = 0;
    for (int c : patch)
      if (attr_[c] == 0x27) tree_palettes |= 1 << (s.words[c] >> 10 & 7);
    // A tree may touch a roof. They use different colours.
    std::vector<int> part[2];
    for (int c : patch) part[tree_palettes >> (s.words[c] >> 10 & 7) & 1].push_back(c);
    for (int k = 0; k < 2; k++)
      if (!part[k].empty()) tops.push_back({ part[k], k == 1 });
  }
  for (auto &top : tops)  // the hole in a burnt roof belongs to the roof
    for (size_t k = 0, count = top.first.size(); k < count && s.dark_world; k++) {
      const int c = top.first[k];
      if (c + 2 < n && (s.words[c] & 0x3ff) == 0x17c && (s.words[c + 1] & 0x3ff) == 0x0fe && (s.words[c + 2] & 0x3ff) == 0x17c) top.first.push_back(c + 1);
    }
  // The hut of the witch: the game does not draw the plain red parts of its roof above Link, they would be holes.
  hut_ = plank_ = -1;
  for (size_t t = 0; t < tops.size() && !s.dark_world; t++) {
    std::vector<int> &roof = tops[t].first;
    auto has = [&](int tile) { return std::any_of(roof.begin(), roof.end(), [&](int c) { return (s.words[c] & 0x3ff) == tile; }); };
    if (tops[t].second || !has(0x12b) || !has(0x16b) || !has(0x10e) || !has(0x152)) continue;
    hut_ = (int)t;
    for (size_t k = 0; k < roof.size(); k++)
      for (int d : { -1, 1, -w_, w_ }) {
        const int c = roof[k] + d, tile = c >= 0 && c < n ? s.words[c] & 0x3ff : 0;
        if ((tile == 0x12d || tile == 0x13b || tile == 0x13d) && std::find(roof.begin(), roof.end(), c) == roof.end()) roof.push_back(c);
        if (tile == 0x165 && plank_ < 0) plank_ = c;
      }
  }
  for (const auto &top : tops) {
    const std::vector<int> &patch = top.first;
    const bool hook = top.second;
    for (int c : patch)
      kind_[c] = hook ? kCanopy : kRoof, patch_[c] = (int)patches_.size();
    // Rows of wall or trunk below: the most common count of all columns.
    int votes[7] = {}, best = 0;
    auto run = [&](int c) {
      int k = 0;
      while (k < 6 && c + (k + 1) * w_ < n && (kind_[c + (k + 1) * w_] == kFace || (hook && kind_[c + (k + 1) * w_] == kTop)) && !IsLiftable(attr_[c + (k + 1) * w_])) k++;
      return k;
    };
    auto is_bottom = [&](int c) { return c + w_ < n && patch_[c + w_] != patch_[c]; };
    for (int c : patch)
      if (is_bottom(c)) votes[run(c)]++;
    for (int k = 1; k < 7; k++)
      if (votes[k] > (best ? votes[best] : 0)) best = k;
    if (hook) {
      for (int c : patch)
        for (int k = 1; is_bottom(c) && k <= best && c + k * w_ < n; k++)
          if (kind_[c + k * w_] == kTop) kind_[c + k * w_] = kFace;
    } else {
      for (int c : patch) {
        if (!is_bottom(c)) continue;
        for (int k = 1; k <= best && c + k * w_ < n; k++)
          if (!(s.words[c + k * w_] & 0x2000)) kind_[c + k * w_] = kWall;
      }
    }
    patches_.push_back({ best, 0, 0 });
  }

  // Cliffs: start at a ledge Link can jump down from and follow the rock face south.
  for (int x = 0; x < w_; x++) {
    for (int y = 0; y < h_; y++) {
      if (!IsSouthLedge(attr_[I(x, y)]) || kind_[I(x, y)] == kRoof || kind_[I(x, y)] == kCanopy)
        continue;
      int e = y;
      while (e + 1 < h_ && IsCliffBody(attr_[I(x, e + 1)]) && !IsOtherEdge(attr_[I(x, e + 1)]) && kind_[I(x, e + 1)] < kRoof)
        e++;
      for (int k = y; k <= e; k++)
        kind_[I(x, k)] = kCliff;
      y = e;
    }
  }
  // The last column of a cliff, where it runs out, has no ledge above it. It would
  // look like a post standing on its own, but its colours give it away.
  for (int pass = 0; pass < 2; pass++) {
    std::vector<int> tips;
    for (int x = 1; x < w_ - 1; x++) {
      for (int y = 0; y < h_; y++) {
        auto loose_rock = [&](int c) { return kind_[c] == kFace && attr_[c] == 0x02 && !high(c); };
        if (!loose_rock(I(x, y))) continue;
        int e = y;
        while (e + 1 < h_ && loose_rock(I(x, e + 1))) e++;
        bool cliff = false, stairs = false;
        for (int k = y; k <= e; k++) {
          for (int d = -1; d <= 1; d += 2) {
            int c = I(x, k);
            cliff |= kind_[c + d] == kCliff && ((s.words[c] ^ s.words[c + d]) & 0x1c00) == 0;
            stairs |= kind_[c + d] == kStairs;
          }
        }
        bool open_top = y == 0 || kind_[I(x, y - 1)] == kFlat || kind_[I(x, y - 1)] == kCliff;
        if (cliff && !stairs && open_top)
          for (int k = y; k <= e; k++) tips.push_back(I(x, k));
        y = e;
      }
    }
    for (int c : tips) kind_[c] = kCliff;
  }
  // A stone head, four cells wide and high, stays one even where it touches a cliff.
  std::vector<uint8_t> head(n, 0);
  for (int y = 0; y + 3 < h_; y++) {
    for (int x = 0; x + 3 < w_; x++) {
      int i = I(x, y), b = i + 3 * w_;
      if (attr_[i] != 0x42 || attr_[i + 3] != 0x42 || attr_[i + 1] != 0x02 || attr_[i + 2] != 0x02 || attr_[i + w_ + 1] != 0x01 || attr_[i + w_ + 2] != 0x01) continue;
      if (attr_[b] != 0x02 || attr_[b + 1] != 0x02 || attr_[b + 2] != 0x02 || attr_[b + 3] != 0x02) continue;
      for (int k = 0; k < 16; k++) head[i + (k >> 2) * w_ + (k & 3)] = 1;
    }
  }
  // Banks and cliffs that do not face the camera show no front: rock close to such
  // a ledge stays on the ground.
  auto ledge = [&](int c) { return kind_[c] != kCliff && ((attr_[c] >= 0x10 && attr_[c] <= 0x1b) || (attr_[c] >= 0x28 && attr_[c] <= 0x2f)); };
  auto rock = [&](int c) { return (kind_[c] == kFace || kind_[c] == kTop) && (attr_[c] == 0x01 || attr_[c] == 0x02) && !high(c) && !head[c]; };
  std::vector<int> ring, next;
  for (int i = 0; i < n; i++)
    if (ledge(i)) ring.push_back(i);
  for (int step = 0; step < 4; step++) {
    next.clear();
    for (int c : ring) {
      int x = c % w_, y = c / w_;
      const int nb[4] = { x > 0 ? c - 1 : -1, x < w_ - 1 ? c + 1 : -1, y > 0 ? c - w_ : -1, y < h_ - 1 ? c + w_ : -1 };
      for (int d : nb)
        if (d >= 0 && rock(d)) kind_[d] = kFlat, next.push_back(d);
    }
    ring.swap(next);
  }
  std::vector<int> uses(1024, 0);
  for (int i = 0; i < n; i++) uses[s.words[i] & 0x3ff]++;
  // Tiles this common are sand or grass, never the inside of a cave.
  auto meadow = [&](int c) { return (attr_[c] == 0x00 || attr_[c] == 0x48) && uses[s.words[c] & 0x3ff] >= n / 400; };
  // Whatever is enclosed by a cliff on both sides and above (cave mouths, the rock
  // over them) belongs to the cliff.
  for (int y = 1; y < h_; y++) {
    int last = -100;
    for (int x = 0; x < w_; x++) {
      Kind k = kind_[I(x, y)];
      if (k == kCliff) {
        if (x - last > 1 && x - last <= 24) {
          // In a longer stretch only plain rock counts, there might be a house between two cliffs.
          bool inside = true, wide = x - last > 9;
          int gap = 0;
          for (int c = last + 1; c < x; c++) {
            Kind above = kind_[I(c, y - 1)], here = kind_[I(c, y)];
            if (wide) {
              bool stone = here != kFlat && here < kRoof && IsCliffBody(attr_[I(c, y)]) && !high(I(c, y));
              gap = stone ? 0 : gap + 1;  // a cave mouth, but not a meadow
              inside &= stone || (above == kCliff && gap <= 6);
            } else
              inside &= above == kCliff || here == kRoof || here == kTop || here == kFace || here == kWall;
          }
          for (int c = last + 1; inside && c < x; c++) {
            if (meadow(I(c, y))) continue;
            kind_[I(c, y)] = kCliff, patch_[I(c, y)] = -1;
            // The drawn edge above it lies on the ground, as everywhere.
            for (int k = y - 1; wide && k >= std::max(y - 3, 0) && kind_[I(c, k)] != kFlat && kind_[I(c, k)] != kCliff && IsCliffBody(attr_[I(c, k)]) && !high(I(c, k)); k--)
              kind_[I(c, k)] = kFlat, patch_[I(c, k)] = -1;
          }
        }
        last = x;
      } else if (k == kWater || k == kCanopy || k == kStairs) {
        last = -100;
      }
    }
  }
  // A thin roof strip lying on top of a cliff is only its upper edge.
  std::vector<int> bottoms(patches_.size(), 0), on_cliff(patches_.size(), 0), size(patches_.size(), 0);
  for (int i = 0; i < n; i++) {
    if (patch_[i] < 0) continue;
    size[patch_[i]]++;
    if (i + w_ < n && patch_[i + w_] != patch_[i])
      bottoms[patch_[i]]++, on_cliff[patch_[i]] += kind_[i + w_] == kCliff;
  }
  for (int i = 0; i < n; i++) {
    int p = patch_[i];
    if (p >= 0 && kind_[i] == kRoof && on_cliff[p] * 2 > bottoms[p] && size[p] <= bottoms[p] * 3)
      kind_[i] = kFlat, patch_[i] = -1;
  }
  // Below a fence and in the middle of a mountain no ledge tells that this is rock. The
  // same tiles are part of a cliff elsewhere, though, so they are not things that stand there.
  std::vector<int> front(1024, 0), side(1024, 0), all(1024, 0);
  auto solid = [&](int c) { return attr_[c] == 0x01 || attr_[c] == 0x02 || attr_[c] == 0x03 || attr_[c] == 0x43; };
  for (int i = 0; i < n; i++)
    if (solid(i)) all[s.words[i] & 0x3ff]++, front[s.words[i] & 0x3ff] += kind_[i] == kCliff, side[s.words[i] & 0x3ff] += kind_[i] == kFlat;
  auto rocky = [&](int c) { int t = s.words[c] & 0x3ff; return !head[c] && solid(c) && !high(c) && (kind_[c] == kFace || kind_[c] == kTop) && (front[t] + side[t]) * 4 > all[t]; };
  auto turn = [&](int c) { int t = s.words[c] & 0x3ff; kind_[c] = front[t] > side[t] ? kCliff : kFlat, patch_[c] = -1; };
  std::vector<int> found;
  for (int i = 0; i < n; i++)
    if (rocky(i) && attr_[i] != 0x02) found.push_back(i);
  for (int i : found) turn(i);
  for (size_t q = 0; q < found.size(); q++) {
    int c = found[q], x = c % w_, y = c / w_;
    const int nb[4] = { x > 0 ? c - 1 : -1, x < w_ - 1 ? c + 1 : -1, y > 0 ? c - w_ : -1, y < h_ - 1 ? c + w_ : -1 };
    for (int d : nb)
      if (d >= 0 && rocky(d)) turn(d), found.push_back(d);
  }
  // So does what has rock all around.
  auto block = [&](int c) { return kind_[c] == kTop && attr_[c] != 0x02 && solid(c) && !high(c); };
  std::fill(seen.begin(), seen.end(), 0);
  for (int i = 0; i < n; i++) {
    if (seen[i] || !block(i)) continue;
    flood(i, block);
    int edges = 0, stone = 0;
    for (int c : patch) {
      int x = c % w_, y = c / w_;
      const int nb[4] = { x > 0 ? c - 1 : -1, x < w_ - 1 ? c + 1 : -1, y > 0 ? c - w_ : -1, y < h_ - 1 ? c + w_ : -1 };
      for (int d : nb)
        if (d >= 0 && !block(d)) edges++, stone += kind_[d] == kCliff || (kind_[d] == kFlat && IsCliffBody(attr_[d]));
    }
    if (stone * 10 > edges * 7)
      for (int c : patch) kind_[c] = kFlat, patch_[c] = -1;
  }
  // The beams over the entrance of a cave are no house: rock lies above them and on both
  // sides. They and the dark mouth below are part of the wall.
  auto beam = [&](int c) { return kind_[c] == kRoof; };
  auto stony = [&](int c) { return kind_[c] == kCliff || kind_[c] == kStairs || (kind_[c] == kFlat && IsCliffBody(attr_[c])); };
  std::fill(seen.begin(), seen.end(), 0);
  for (int i = 0; i < n; i++) {
    if (seen[i] || !beam(i)) continue;
    flood(i, beam);
    if (patch.size() > 40) continue;
    int edges = 0, stone = 0, bottom = 0;
    for (int c : patch) {
      int x = c % w_, y = c / w_;
      bottom = std::max(bottom, y);
      const int nb[3] = { x > 0 ? c - 1 : -1, x < w_ - 1 ? c + 1 : -1, y > 0 ? c - w_ : -1 };
      for (int d : nb)
        if (d >= 0 && !beam(d)) edges++, stone += stony(d);
    }
    if (stone < edges || bottom + 1 >= h_) continue;
    const std::vector<int> beams = patch;
    bool mouth = false;
    for (int c : beams) mouth |= c / w_ == bottom && kind_[c + w_] == kFlat && !IsCliffBody(attr_[c + w_]) && !meadow(c + w_);
    // Something that stands alone has open ground a few cells further.
    int left = w_, right = 0, top = h_;
    for (int c : beams) left = std::min(left, c % w_), right = std::max(right, c % w_), top = std::min(top, c / w_);
    if (left < 5 || right + 5 >= w_ || top < 4) continue;
    for (int k = 1; k <= 5; k++) mouth = mouth && stony(I(left - k, top)) && stony(I(right + k, top)) && (k > 4 || stony(I((left + right) / 2, top - k)));
    if (!mouth) continue;
    for (int c : beams) {
      kind_[c] = kCliff, patch_[c] = -1;
      if (!IsCliffBody(attr_[c])) attr_[c] = 0x01;
      for (int d = c + w_; c / w_ == bottom && d < n && d / w_ <= bottom + 3 && kind_[d] == kFlat && !IsCliffBody(attr_[d]) && !meadow(d); d += w_) kind_[d] = kCliff;
    }
  }
  // Broad strips along stairs are drawn from above. They lie in the slope like the steps.
  auto beside = [&](int c) { return (kind_[c] == kFace || kind_[c] == kTop) && !high(c) && !IsLiftable(attr_[c]); };
  found.clear();
  for (int x = 2; x < w_ - 2; x++) {
    for (int y = 0; y < h_; y++) {
      for (int d = -1; d <= 1; d += 2) {
        auto strip = [&](int k) { return kind_[I(x, k)] == kStairs && beside(I(x + d, k)) && beside(I(x + 2 * d, k)); };
        if (!strip(y) || (y > 0 && strip(y - 1))) continue;
        int e = y;
        while (e + 1 < h_ && strip(e + 1)) e++;
        if (e - y < 4) continue;
        // Their upper and lower ends reach a little beyond the steps.
        while (y > 0 && e - y < 14 && beside(I(x + d, y - 1)) && beside(I(x + 2 * d, y - 1)) && kind_[I(x, y - 1)] == kFlat) y--;
        for (int k = y; k <= e; k++) found.push_back(I(x + d, k)), found.push_back(I(x + 2 * d, k));
        y = e;
      }
    }
  }
  for (int c : found) kind_[c] = kStairs, patch_[c] = -1;
  // The rungs of a ladder are framed by one cell on each side, which leans on the cliff too.
  found.clear();
  // So is the narrow banister of the village stairs.
  for (int y = 0; y < h_; y++)
    for (int x = 1; x < w_ - 1; x++)
      if ((s.words[I(x, y)] & 0x1fff) == 0xd10 && kind_[I(x, y)] != kStairs && (kind_[I(x - 1, y)] == kStairs || kind_[I(x + 1, y)] == kStairs)) found.push_back(I(x, y));
  for (int y = 0; y < h_; y++) {
    for (int x = 1; x < w_ - 2; x++) {
      auto step = [&](int c) { return kind_[I(c, y)] == kStairs && attr_[I(c, y)] == 0x22; };
      if (!step(x) || !step(x + 1) || step(x - 1) || step(x + 2) || x < 2 || x + 3 >= w_) continue;
      if (beside(I(x - 1, y)) && beside(I(x + 2, y)) && kind_[I(x - 2, y)] == kCliff && kind_[I(x + 3, y)] == kCliff) found.push_back(I(x - 1, y)), found.push_back(I(x + 2, y));
    }
  }
  for (int c : found) kind_[c] = kStairs, patch_[c] = -1;
  // The stone borders of the Eastern Palace stand on the edge of the upper plain, and so
  // does the lip of rock where a piece of them is missing.
  rim_.assign(n, 0);
  for (int i = 0; i < n; i++) {
    int x = from_[i] % 512, y = from_[i] / 512, tile = s.words[i] & 0x3ff, colours = s.words[i] >> 10 & 7;
    if (s.dark_world || from_[i] < 0 || x < 384 || y < 192 || y >= 320) continue;
    bool border = colours == 7 && ((tile >= 0x143 && tile <= 0x147) || (tile >= 0x153 && tile <= 0x157) || (tile >= 0x164 && tile <= 0x167) || (tile >= 0x174 && tile <= 0x177));
    if (border || (colours == 2 && (tile == 0x4c || tile == 0x4e || tile == 0x4f || tile == 0x5c)))
      rim_[i] = border ? 2 : 1, kind_[i] = kFlat, patch_[i] = -1;
  }
  // Roofs below the lower border of Death Mountain do not stand on its walls.
  for (int i = 0; i < n; i++)
    if (from_[i] >= 0 && from_[i] / 512 >= 126 && from_[i] / 512 < 128 && from_[i] % 512 >= 192 && from_[i] % 512 < 448 && i + 2 * w_ >= (h_ - kHd2dMargin) * w_ &&
        (attr_[i] == 0x01 || attr_[i] == 0x02) && (kind_[i] == kFace || kind_[i] == kTop || kind_[i] == kWall)) kind_[i] = kFlat, patch_[i] = -1;
  for (int i = 0; i < n; i++)
    if (yard_ >= 0 && attr_[i] == 0x01 && (from_[i] == 422 * 512 + 26 || from_[i] == 422 * 512 + 49)) kind_[i] = kTop;  // its corners are part of the wall
  // The end of the ledge above the chasm is rock like the rest of it, no post.
  for (int i = 0; i < n; i++)
    if (from_[i] >= 0 && from_[i] / 512 >= 118 && from_[i] / 512 < 124 && from_[i] % 512 >= 306 && from_[i] % 512 < 312 && (kind_[i] == kFace || kind_[i] == kTop)) kind_[i] = kFlat, patch_[i] = -1;
  // The rim of a pond is drawn into the water: no object.
  for (int x = 0; x < w_; x++) {
    for (int y = 1; y < h_; y++) {
      if (kind_[I(x, y - 1)] != kWater) continue;
      for (int k = y; k < h_ && k < y + 4 && (kind_[I(x, k)] == kFace || kind_[I(x, k)] == kTop); k++) kind_[I(x, k)] = kFlat;
    }
  }
}

// Finds a ground height for every cell so that cliffs and stairs climb by their
// drawn height, everything else is as flat as possible, and heights fade back to
// zero away from cliffs. The last part matters because the original map is not
// consistent: many cliffs simply end and one can walk around them.
// The ground consists of level plains. Heights change only where the map shows it: at
// cliffs and stairs, across banks drawn from the side or from behind, and on a short
// ramp where the end of a cliff leaves an open way between two plains.
void Terrain::SolveGround(const Hd2dScene &s) {
  const bool dark_world = s.dark_world;
  const int n = w_ * h_, kOpen = 12;  // ways of less than 2 * kOpen cells separate two plains
  const float kLevel = 28;
  // Cliffs come in fixed levels, each a bit higher than Link. In a front a level takes
  // four rows below the ledge. What is lower than that is only a step.
  auto front = [&](int rows) { return rows < 4 ? rows * kCell * kCliffSlope : std::max(1.0f, std::round((rows - 1) / 4.0f)) * kLevel; };
  std::vector<uint8_t> barrier(n), slope(n);
  // Bridges are left out: the ground below them comes from what is around it.
  decks_.clear(), deck_.assign(n, -1);
  for (const Bridge &b : kBridges) {
    if (b.dark_world != dark_world) continue;
    Deck d = { w_, h_, -1, -1, b.across, 0, 0, -1, !b.dark_world && b.y1 < 100 };
    for (int i = 0; i < n; i++) {
      int x = from_[i] % 512, y = from_[i] / 512;
      if (from_[i] < 0 || x < b.x0 || x > b.x1 || y < b.y0 || y > b.y1 || attr_[i] == 0x20) continue;  // 0x20: a hole
      deck_[i] = (int)decks_.size(), kind_[i] = kFlat, patch_[i] = -1, barrier[i] = 1;
      d.x0 = std::min(d.x0, i % w_), d.x1 = std::max(d.x1, i % w_), d.y0 = std::min(d.y0, i / w_), d.y1 = std::max(d.y1, i / w_);
      if (y <= b.parapet) d.parapet = std::max(d.parapet, i / w_);
    }
    if (d.x1 >= 0) decks_.push_back(d);
  }
  // Set by hand to be nothing but rock.
  const int corner = s.open_world ? -1 : from_[I(kHd2dMargin, kHd2dMargin)];  // there one sees what is behind
  auto behind = [&](int from) {
    for (const Behind &b : kBehind)
      if (corner == b.area_y * 512 + b.area_x && from % 512 >= b.x0 && from % 512 <= b.x1 && from / 512 >= b.y0 && from / 512 <= b.y1) return true;
    return false;
  };
  for (int i = 0; i < n; i++)
    if (from_[i] >= 0 && (HeightMap(dark_world)[from_[i]] == kHeightRock || behind(from_[i])) && kind_[i] != kStairs) {
      if (kind_[i] != kCliff) kind_[i] = kFlat;
      patch_[i] = -1, barrier[i] = 1;
      if (attr_[i] < 0x01 || attr_[i] > 0x03) attr_[i] = 0x01;
    }
  for (int i = 0; i < n; i++) slope[i] = kind_[i] == kCliff || kind_[i] == kStairs;
  // Posts beside the stairs stand in the slope as well.
  for (int y = 0; y < h_; y++) {
    for (int x = 0; x < w_; x++) {
      if (kind_[I(x, y)] != kStairs) continue;
      for (int d = -1; d <= 1; d += 2) {
        int posts = 0;
        while (x + d * (posts + 1) >= 0 && x + d * (posts + 1) < w_ && posts < 5 && IsObject(kind_[I(x + d * (posts + 1), y)])) posts++;
        int end = x + d * (posts + 1);
        if (end < 0 || end >= w_ || posts > (slope[I(end, y)] ? 4 : 2)) continue;
        for (int k = 1; k <= posts; k++) slope[I(x + d * k, y)] = 2;
      }
    }
  }
  auto steep = [&](int i) { return slope[i] != 0; };
  auto rock = [&](int i) { return deck_[i] < 0 && (attr_[i] == 0x01 || attr_[i] == 0x02 || attr_[i] == 0x03 || attr_[i] == 0x43); };
  // Beside a ledge that faces east or west everything down to the open ground is a wall
  // seen from the side, even where a slanted front runs into it.
  for (int y = 0; y < h_; y++) {
    for (int x = 10; x < w_ - 10; x++) {
      int i = I(x, y), out = attr_[i] == 0x2a ? -1 : attr_[i] == 0x2b ? 1 : 0, cells = 1;
      if (!out || steep(i)) continue;
      while (cells < 9 && rock(i + out * cells)) cells++;
      if (cells > 8 || steep(i + out * cells)) continue;
      for (int k = 1; k < cells; k++) slope[i + out * k] = 0, barrier[i + out * k] = 1;
    }
  }
  for (int i = 0; i < n; i++) {
    uint8_t a = attr_[i];
    bool ledge = (a >= 0x10 && a <= 0x1b) || (a >= 0x28 && a <= 0x2f), rock = a == 0x01 || a == 0x02 || a == 0x03 || a == 0x43;
    barrier[i] = barrier[i] || steep(i) || (kind_[i] == kFlat && (ledge || rock));
  }
  auto around = [&](int c, auto &&visit) {
    int x = c % w_, y = c / w_;
    if (x > 0) visit(c - 1);
    if (x < w_ - 1) visit(c + 1);
    if (y > 0) visit(c - w_);
    if (y < h_ - 1) visit(c + w_);
  };

  // 1. Find the plains, the wide open parts first. Narrow ways join the plain they lead to.
  std::vector<int> room(n, kOpen), queue, plain(n, -1);
  for (int i = 0; i < n; i++)
    if (barrier[i]) room[i] = 0, queue.push_back(i);
  for (size_t q = 0; q < queue.size(); q++)
    around(queue[q], [&](int d) { if (room[d] > room[queue[q]] + 1) room[d] = room[queue[q]] + 1, queue.push_back(d); });
  int plains = 0;
  // A lake has one height, however narrow it gets.
  auto water = [&](int i) { return kind_[i] == kWater; };
  auto inside = [&](int i) { return i % w_ >= kHd2dMargin && i % w_ < w_ - kHd2dMargin && i / w_ >= kHd2dMargin && i / w_ < h_ - kHd2dMargin; };
  auto apart = [&](int c, int d) { return (shore_[c] || shore_[d]) && inside(c) != inside(d); };  // the strip does not join the lakes of two areas
  for (int i = 0; i < n; i++) {
    if (!water(i) || plain[i] >= 0) continue;
    queue.assign(1, i), plain[i] = plains;
    for (size_t q = 0; q < queue.size(); q++)
      around(queue[q], [&](int d) { if (water(d) && plain[d] < 0 && !apart(queue[q], d)) plain[d] = plains, queue.push_back(d); });
    plains++;
  }
  // Plains and slopes that were set by hand.
  std::vector<float> by_hand(plains, 1e9f);  // heights of the first plains
  if (falls_) {
    // Its lake goes around the falls without a step, so their heights contradict it. Its long arm in the west goes down
    // so slowly that nobody sees it, a plain for every pixel of height.
    const int lake = plain[I(kHd2dMargin + 60, kHd2dMargin + 25)], between = plain[I(kHd2dMargin + 116, kHd2dMargin + 86)], river = plain[I(kHd2dMargin + 119, kHd2dMargin - 10)];
    if (lake >= 0 && between >= 0 && lake != between) {
      by_hand[lake] = kLake, by_hand[between] = kLake - kFall;
      if (river >= 0 && river != lake) by_hand[river] = kLake + kFall;
      const int first = plains - 1;  // lower by 1, 2, 3...
      plains += 2 * kFall;
      for (int k = 1; k <= 2 * kFall; k++) by_hand.push_back((float)(kLake - k));
      for (int i = 0; i < n; i++) {
        const int down = (int)std::lround(2 * kFall * std::min(std::max((i / w_ - kHd2dMargin - 50) / 44.0f, 0.0f), 1.0f));
        if (plain[i] == lake && down) plain[i] = first + down;
      }
    }
  }
  const int slope_plain = plains;
  const std::vector<uint8_t> &set = HeightMap(dark_world);
  const bool castle = !dark_world && corner == 192 * 512 + 192;
  auto given = [&](int i) {
    if (from_[i] < 0) return (uint8_t)kHeightNone;
    const uint8_t g = set[from_[i]];
    // Around Hyrule Castle the lawn is as high as in its courtyard, the walls between them have the same
    // height on both sides. Nobody sees the step this makes at the western border of the area.
    const int x = from_[i] % 512, y = from_[i] / 512;
    if (!castle || g == kHeightNone || g == kHeightRock || y >= (x < 256 ? 250 : 272)) return g;
    if (y >= 192 && x >= 214 && x < 298) return g > 70 || g == kHeightSlope ? (uint8_t)70 : g;
    if (g == kHeightSlope || g == 70) return (uint8_t)(kind_[i] == kWater ? 60 : 70);
    return g > 70 ? (uint8_t)(g - 10) : g;
  };
  std::map<int, int> plain_of;
  by_hand.push_back(0), plain_of[kHeightSlope] = plains++;
  bool slopes = false;
  queue.clear();
  for (int i = 0; i < n; i++) {
    int g = given(i);
    if (g == kHeightNone || g == kHeightRock || barrier[i]) continue;
    if (plain[i] >= 0) {  // a lake
      if (g != kHeightSlope && !shore_[i] && by_hand[plain[i]] > 1e8f) by_hand[plain[i]] = (g - 100) * kLevel / 10;
      continue;
    }
    auto it = plain_of.find(g);
    if (it == plain_of.end()) by_hand.push_back((g - 100) * kLevel / 10), it = plain_of.insert({ g, plains++ }).first;
    plain[i] = it->second, queue.push_back(i), slopes |= g == kHeightSlope;
  }
  // Where a bush was cut or a stone lifted the ground is as high as around it.
  for (size_t q = 0; q < queue.size(); q++)
    around(queue[q], [&](int d) { if (plain[d] < 0 && !barrier[d] && from_[d] >= 0) plain[d] = plain[queue[q]], queue.push_back(d); });
  // A slope that reaches the edge of the area goes on beyond it.
  if (slopes) {
    for (int x = 0; x < w_; x++) {
      for (int step : { -1, 1 }) {
        int y = step < 0 ? kHd2dMargin : h_ - 1 - kHd2dMargin;
        if (plain[I(x, y)] != slope_plain) continue;
        for (y += step; y >= 0 && y < h_ && from_[I(x, y)] < 0 && plain[I(x, y)] < 0 && !barrier[I(x, y)]; y += step) plain[I(x, y)] = slope_plain;
      }
    }
  }
  auto fixed = [&](int p) { return p >= 0 && p < (int)by_hand.size() && by_hand[p] < 1e8f; };
  for (int level = kOpen; level > 0; level--) {
    queue.clear();
    for (int i = 0; i < n; i++)
      if (plain[i] >= 0 && !water(i) && !fixed(plain[i])) queue.push_back(i);
    auto spread = [&](size_t q) {
      for (; q < queue.size(); q++)
        around(queue[q], [&](int d) { if (plain[d] < 0 && room[d] >= level) plain[d] = plain[queue[q]], queue.push_back(d); });
    };
    spread(0);
    for (int i = 0; i < n; i++) {
      if (plain[i] >= 0 || room[i] < level) continue;
      plain[i] = plains++;
      size_t start = queue.size();
      queue.push_back(i);
      spread(start);
    }
  }

  // 2. Every column of a cliff tells how far the plain above it lies over the one below.
  struct Run { int x, top, bottom, above, below; float drop; };  // rows of the slope; the cells it connects or -1; its height
  std::vector<Run> runs;
  std::map<std::pair<int, int>, std::vector<float>> drops;
  std::map<std::pair<int, int>, float> ways, columns;
  // Outside of the area its border is only repeated, which must not add up to mountains.
  auto trust = [&](int i) {
    int x = i % w_, y = i / w_;
    if (s.open_world) return from_[i] < 0 ? 0.05f : 1.0f;
    return x < kHd2dMargin || y < kHd2dMargin || x >= w_ - kHd2dMargin || y >= h_ - kHd2dMargin ? 0.05f : 1.0f;
  };
  for (int x = 0; x < w_; x++) {
    for (int y = 0; y < h_; y++) {
      if (!steep(I(x, y))) continue;
      Run r = { x, y, y, -1, -1, 0 };
      while (r.bottom + 1 < h_ && steep(I(x, r.bottom + 1))) r.bottom++;
      r.drop = front(r.bottom - r.top + 1);
      for (int k = r.top - 1; k >= std::max(r.top - 6, 0) && r.above < 0 && !steep(I(x, k)); k--)
        if (!barrier[I(x, k)]) r.above = I(x, k);
      for (int k = r.bottom + 1; k <= std::min(r.bottom + 6, h_ - 1) && r.below < 0 && !steep(I(x, k)); k++)
        if (!barrier[I(x, k)]) r.below = I(x, k);
      if (r.above >= 0 && r.below >= 0 && plain[r.above] != plain[r.below])
        drops[{ plain[r.above], plain[r.below] }].push_back(r.drop), columns[{ plain[r.above], plain[r.below] }] += trust(I(x, (r.top + r.bottom) / 2));
      runs.push_back(r);
      y = r.bottom;
    }
  }
  for (int i = 0; i < n; i++) {
    int right = i % w_ < w_ - 1 ? i + 1 : i, down = i + w_ < n ? i + w_ : i;
    for (int d : { right, down })
      if (plain[i] >= 0 && plain[d] >= 0 && plain[i] != plain[d]) ways[{ std::min(plain[i], plain[d]), std::max(plain[i], plain[d]) }] ++;
  }
  // Seen from the side a level is two cells wide. The ledge Link can jump from is at its
  // upper edge, so it also tells which side is the higher one.
  // The back of a cliff looks the same for every height: at least one level.
  std::map<std::pair<int, int>, float> backs;
  auto open_cell = [&](int i, int step, int most) {  // the first one in this direction
    for (int k = 0; k <= most; k++, i += step) {
      if (i < 0 || i >= n || steep(i)) return -1;
      if (plain[i] >= 0) return i;
    }
    return -1;
  };
  for (int y = 10; y < h_ - 10; y++) {
    for (int x = 10; x < w_ - 10; x++) {
      int i = I(x, y), a = attr_[i];
      if (steep(i) || (a != 0x28 && a != 0x2a && a != 0x2b)) continue;
      int out = a == 0x2a ? -1 : a == 0x2b ? 1 : -w_, cells = 1;
      while (cells < 9 && rock(i + out * cells) && !steep(i + out * cells)) cells++;
      int low = open_cell(i + out * cells, out, 2), high = open_cell(i - out, -out, 4);
      if (cells < 2 || cells > 8 || low < 0 || high < 0 || plain[low] == plain[high]) continue;
      std::pair<int, int> key(plain[high], plain[low]);
      if (a == 0x28)
        backs[key] += trust(i) < 1 ? 0 : 1;
      else
        drops[key].push_back(std::max(1, (cells - 1) / 2) * kLevel), columns[key] += trust(i) * (cells & 1 ? 1 : 0.3f);
    }
  }
  struct Link { int a, b; float drop, weight, limit; bool least = false; };
  std::vector<Link> links;
  for (auto &d : drops) {
    std::vector<float> &v = d.second;
    std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end());
    links.push_back({ d.first.first, d.first.second, v[v.size() / 2], columns[d.first], std::max(8.0f, v[v.size() / 2] / 2) });
  }
  for (auto &b : backs)
    if (b.second > 0) links.push_back({ b.first.first, b.first.second, kLevel, 0.3f * b.second, 14, true });
  for (auto &w : ways) links.push_back({ w.first.first, w.first.second, 0, 0.3f * w.second, 16 });
  // A bank without a front does not tell its height. Without any other hint it is low.
  std::vector<int> nearest(plain);
  queue.clear();
  for (int i = 0; i < n; i++)
    if (nearest[i] >= 0) queue.push_back(i);
  for (size_t q = 0; q < queue.size(); q++)
    around(queue[q], [&](int d) { if (nearest[d] < 0) nearest[d] = nearest[queue[q]], queue.push_back(d); });
  std::map<std::pair<int, int>, float> banks;
  for (int i = 0; i < n; i++) {
    int right = i % w_ < w_ - 1 ? i + 1 : i, down = i + w_ < n ? i + w_ : i;
    for (int d : { right, down }) {
      std::pair<int, int> key(std::min(nearest[i], nearest[d]), std::max(nearest[i], nearest[d]));
      if (key.first >= 0 && key.first != key.second && !steep(i) && !steep(d) && !ways.count(key)) banks[key] += trust(i);
    }
  }
  for (auto &b : banks) links.push_back({ b.first.first, b.first.second, 0, 0.03f * b.second, 40 });
  if (slopes) links.erase(std::remove_if(links.begin(), links.end(), [&](const Link &l) { return l.a == slope_plain || l.b == slope_plain; }), links.end());
  std::vector<float> size(plains, 0), level(plains, 0), sum(plains), weight(plains);
  for (int i = 0; i < n; i++)
    if (plain[i] >= 0) size[plain[i]]++;
  for (int p = 0; p < plains; p++)
    if (fixed(p)) level[p] = by_hand[p];
  // The maps contradict themselves here and there. Minimizing the absolute error keeps
  // most cliffs exact. Beyond its limit an error counts more and more, so that it is
  // shared by several cliffs instead of making one way impossibly steep.
  std::vector<std::vector<int>> at(plains);
  for (int k = 0; k < (int)links.size(); k++) at[links[k].a].push_back(k), at[links[k].b].push_back(k);
  for (int round = 0; round < 24; round++) {
    float soft = std::max(8.0f * std::pow(0.75f, (float)round), 0.05f);
    std::vector<float> w(links.size());
    for (size_t k = 0; k < links.size(); k++) {
      float error = level[links[k].a] - level[links[k].b] - links[k].drop;
      if (links[k].least && error > 0) continue;
      error = std::fabs(error);
      w[k] = links[k].weight / std::max(std::min(error, links[k].limit), soft);
    }
    for (int iter = 0; iter < 60; iter++) {
      for (int p = 0; p < plains; p++) {
        if (fixed(p)) continue;
        float s = 0, t = 1e-6f * size[p];
        for (int k : at[p]) {
          const Link &l = links[k];
          s += w[k] * (l.a == p ? level[l.b] + l.drop : level[l.a] - l.drop), t += w[k];
        }
        if (t > 0) level[p] += (iter & 1 ? 1.5f : 1.0f) * (s / t - level[p]);
      }
    }
  }

  // 3. Heights of the open cells: level, except for the ramps.
  cell_h_.assign(n, 0.0f);
  std::vector<float> pinned(n, 1e9f);
  std::vector<int> reach(n, 0);  // how many cells further a ramp may go
  for (int i = 0; i < n; i++)
    if (plain[i] >= 0) cell_h_[i] = level[plain[i]];
  queue.clear();
  auto ramp = [&](int i, float height) {
    if (fixed(plain[i])) return;
    int cells = std::min(2 + (int)(std::fabs(height) / 7), 8);
    if (reach[i] < cells) reach[i] = cells, queue.push_back(i);
  };
  for (int i = 0; i < n; i++)
    if (plain[i] >= 0)
      around(i, [&](int d) { if (plain[d] >= 0 && std::fabs(cell_h_[d] - cell_h_[i]) > 0.4f) ramp(i, cell_h_[d] - cell_h_[i]); });
  for (const Run &r : runs) {
    if (r.above < 0 || r.below < 0) continue;
    // A cliff between two places of the same height, for example one that ends on both
    // sides in the open: the ground swells towards its edge.
    float drop = r.drop, missing = drop - (cell_h_[r.above] - cell_h_[r.below]);
    if (missing < std::max(8.0f, 0.35f * drop)) continue;
    float swell = std::min(missing / 2, 14.0f);  // more would pile up a hill that nobody has drawn
    if (!fixed(plain[r.above])) pinned[r.above] = level[plain[r.above]] + swell;
    if (!fixed(plain[r.below])) pinned[r.below] = level[plain[r.below]] - swell;
    ramp(r.above, swell), ramp(r.below, swell);
  }
  for (size_t q = 0; q < queue.size(); q++)
    around(queue[q], [&](int d) { if (plain[d] >= 0 && !fixed(plain[d]) && reach[d] < reach[queue[q]] - 1) reach[d] = reach[queue[q]] - 1, queue.push_back(d); });
  std::vector<int> free;
  for (int i = 0; i < n; i++) {
    if (pinned[i] < 1e8f) cell_h_[i] = pinned[i];
    else if (reach[i] > 0) free.push_back(i);
  }
  for (int iter = 0; iter < 80; iter++) {
    for (int i : free) {
      float s = 0, t = 0;
      around(i, [&](int d) { if (plain[d] >= 0) s += cell_h_[d], t++; });
      if (t > 0) cell_h_[i] += 1.5f * (s / t - cell_h_[i]);
    }
  }

  // No ramp is steeper than Link can climb. Where the space above is too short, the ramp
  // reaches further into both plains.
  const float kSteepest = 5.0f;  // per cell
  std::vector<float> least(cell_h_), most(cell_h_);
  for (int side = 0; side < 2; side++) {
    std::vector<float> &bound = side ? most : least;
    float sign = side ? -1.0f : 1.0f;
    queue.clear();
    for (int i = 0; i < n; i++) {
      bool steeper = false;
      if (plain[i] >= 0) around(i, [&](int d) { steeper |= plain[d] >= 0 && std::fabs(cell_h_[d] - cell_h_[i]) > kSteepest; });
      if (steeper) queue.push_back(i);
    }
    for (size_t q = 0; q < queue.size(); q++) {
      int c = queue[q];
      around(c, [&](int d) {
        if (plain[d] < 0 || sign * (bound[d] - bound[c]) <= kSteepest + 0.01f) return;
        bound[d] = bound[c] + sign * kSteepest, queue.push_back(d);
      });
    }
  }
  for (int i = 0; i < n; i++)
    if (plain[i] >= 0) cell_h_[i] = fixed(plain[i]) ? level[plain[i]] : (least[i] + most[i]) / 2;
  // Next to a plain set by hand the others give way.
  if (by_hand.size() > (size_t)slope_plain + 1) {
    std::vector<uint8_t> settled(n);
    queue.clear();
    for (int i = 0; i < n; i++)
      if (fixed(plain[i]) && plain[i] != slope_plain) settled[i] = 1, queue.push_back(i);
    for (size_t q = 0; q < queue.size(); q++) {
      int c = queue[q];
      around(c, [&](int d) {
        if (plain[d] < 0 || settled[d] || plain[d] == slope_plain || water(d) != water(c)) return;
        float h = std::min(std::max(cell_h_[d], cell_h_[c] - 4.0f), cell_h_[c] + 4.0f);
        if (h != cell_h_[d]) cell_h_[d] = h, settled[d] = 1, queue.push_back(d);
      });
    }
  }
  // The slopes set by hand lie between the plains around them.
  if (slopes) {
    std::vector<int> cells;
    std::vector<uint8_t> done(n);
    queue.clear();
    for (int i = 0; i < n; i++)
      if (plain[i] >= 0 && plain[i] != slope_plain) done[i] = 1, queue.push_back(i);
    for (size_t q = 0; q < queue.size(); q++)
      around(queue[q], [&](int d) { if (!done[d] && plain[d] == slope_plain) done[d] = 1, cell_h_[d] = cell_h_[queue[q]], cells.push_back(d), queue.push_back(d); });
    for (int iter = 0; iter < 300; iter++) {
      for (int i : cells) {
        float s = 0, t = 0;
        around(i, [&](int d) { if (plain[d] >= 0) s += cell_h_[d], t++; });
        if (t > 0) cell_h_[i] += 1.8f * (s / t - cell_h_[i]);
      }
    }
    // One that touches no plain counts as rock.
    for (int i = 0; i < n; i++)
      if (plain[i] == slope_plain && !done[i]) plain[i] = -1;
  }
  // A border belongs to the highest plain it touches.
  for (int pass = 0; pass < 2; pass++) {
    std::vector<int> next(n, -1);
    queue.clear();
    for (int i = 0; i < n; i++) {
      if (!rim_[i] || plain[i] >= 0) continue;
      around(i, [&](int d) { if (plain[d] >= 0 && !rim_[d] && !water(d) && (next[i] < 0 || cell_h_[d] > cell_h_[next[i]])) next[i] = d; });
    }
    for (int i = 0; i < n; i++)
      if (next[i] >= 0) plain[i] = plain[next[i]], cell_h_[i] = cell_h_[next[i]], queue.push_back(i);
    for (size_t q = 0; q < queue.size(); q++)
      around(queue[q], [&](int d) { if (rim_[d] && plain[d] < 0) plain[d] = plain[queue[q]], cell_h_[d] = cell_h_[queue[q]], queue.push_back(d); });
  }
  plains_ = plain;
  // A landing stage stands a little above the water, where the ladder behind it ends. It is a
  // body of its own, the water goes on below it.
  const float kStage = 3;  // over the plain, which lies 5 above the water
  stages_.clear(), stage_.assign(n, -1), ladder_.assign(n, -1);
  for (int i = 0; i + 2 * w_ + 3 < n; i++) {
    auto tile = [&](int c) { return s.words[c] & 0x3ff; };
    if (tile(i) != 0x1e7 || tile(i + 1) != 0x1e8 || tile(i + w_) != 0x1f7 || tile(i + 2 * w_) != 0x1e9 || i % w_ > w_ - 4) continue;
    int rows = 0;  // of the ladder that ends on it
    auto step = [&](int c) { return tile(c) == 0x07e && kind_[c + 1] == kStairs && kind_[c + 2] == kStairs; };  // its rails may count as rock
    while (i - (rows + 1) * w_ >= 0 && step(i - (rows + 1) * w_)) rows++;
    for (int k = 1; k <= rows; k++)
      for (int c = 0; c < 4; c++) ladder_[i - k * w_ + c] = (int)stages_.size();
    stages_.push_back({ i, rows, cell_h_[i] + kStage });
    for (int c = 0; c < 12; c++) stage_[i + c / 4 * w_ + c % 4] = (int)stages_.size() - 1, cell_h_[i + c / 4 * w_ + c % 4] += kStage;
  }

  // 4. Stairs connect their two ends in even steps.
  std::vector<uint8_t> known(n);
  for (int i = 0; i < n; i++) known[i] = plain[i] >= 0;
  for (const Run &r : runs) {
    if (r.above < 0 && r.below < 0) continue;
    int stairs = 0, rows = r.bottom - r.top + 1;
    for (int y = r.top; y <= r.bottom; y++) stairs += kind_[I(r.x, y)] == kStairs || slope[I(r.x, y)] == 2;
    if (stairs * 2 < rows) {  // rock that only touches a post
      for (int y = r.top; y <= r.bottom; y++) slope[I(r.x, y)] = 1;
      continue;
    }
    float high = r.above >= 0 ? cell_h_[r.above] : cell_h_[r.below] + r.drop, low = r.below >= 0 ? cell_h_[r.below] : high - r.drop;
    for (int k = 0; k < rows; k++) cell_h_[I(r.x, r.top + k)] = high + (low - high) * (k + 0.5f) / rows, known[I(r.x, r.top + k)] = 1;
  }
  for (int i = 0; i < n; i++)
    if (stage_[i] >= 0) cell_h_[i] -= kStage;
  // A post takes the height of the step beside it.
  for (int i = 0; i < n; i++) {
    if (kind_[i] != kStairs) continue;
    for (int d = -1; d <= 1; d += 2)
      for (int c = i + d; c >= 0 && c < n && slope[c] == 2; c += d) cell_h_[c] = cell_h_[i], known[c] = 1;
  }
  // Stairs in a cliff climb exactly where the rock beside them does, else their banisters
  // would be bent. Every row of them stays level.
  struct Tread { int first, last; float low, high; };
  std::vector<Tread> treads;
  {
    auto step = [&](int i) { return kind_[i] == kStairs || slope[i] == 2; };
    std::vector<uint8_t> seen(n);
    for (int i = 0; i < n; i++) {
      if (seen[i] || !step(i)) continue;
      queue.assign(1, i), seen[i] = 1;
      for (size_t q = 0; q < queue.size(); q++)
        around(queue[q], [&](int d) { if (!seen[d] && step(d)) seen[d] = 1, queue.push_back(d); });
      std::vector<Tread> rows;
      int left = 0, right = 0;
      for (int c : queue) {
        if (c % w_ == 0 || step(c - 1)) continue;
        int e = c;
        while (e % w_ < w_ - 1 && step(e + 1)) e++;
        rows.push_back({ c, e, 0, 0 });
        left += !known[c - 1], right += e % w_ < w_ - 1 && !known[e + 1];
      }
      if (left < 3 || right < 3 || std::any_of(queue.begin(), queue.end(), [&](int c) { return c + w_ < n && stage_[c + w_] >= 0; })) continue;
      float low = 1e9f, high = -1e9f;
      for (int c : queue) {
        around(c, [&](int d) { if (plain[d] >= 0) low = std::min(low, cell_h_[d]), high = std::max(high, cell_h_[d]); });
        known[c] = 0;
      }
      for (Tread &t : rows) t.low = low, t.high = high;
      treads.insert(treads.end(), rows.begin(), rows.end());
    }
  }
  auto level_treads = [&]() {
    for (const Tread &t : treads) {
      // Level ground beside it counts most, then a cliff that faces the same way, then any rock.
      float s = 0, k = 0;
      for (int c : { t.first - 1, t.last + 1 }) {
        float weight = plain[c] >= 0 ? 1 : kind_[c] == kCliff ? 0.01f : 0.0001f;
        s += weight * cell_h_[c], k += weight;
      }
      float h = std::min(std::max(s / k, t.low), t.high);
      for (int c = t.first; c <= t.last; c++) cell_h_[c] = h;
    }
  };
  // Some areas end in the middle of a cliff seen from the side, so nothing shows its
  // upper edge. It rises by one level every two cells up to the border.
  for (int seam : { (int)kHd2dMargin, w_ - kHd2dMargin }) {
    for (int y = 0; y < h_; y++) {
      auto wall = [&](int x) { return !known[I(x, y)] && rock(I(x, y)); };
      int l = seam, r = seam - 1;
      while (l > seam - 10 && wall(l - 1)) l--;
      while (r < seam + 9 && wall(r + 1)) r++;
      if (l > seam - 3 || r < seam + 2 || l <= seam - 10 || r >= seam + 9 || !known[I(l - 1, y)] || !known[I(r + 1, y)]) continue;
      // The foot of such a wall runs straight down, and it is longer than a low front.
      int up = y, down = y;
      while (up > 0 && rock(I(seam, up - 1))) up--;
      while (down < h_ - 1 && rock(I(seam, down + 1))) down++;
      auto foot = [&](int x) { return attr_[I(x, y)] == 0x02 && ((y > 0 && attr_[I(x, y - 1)] == 0x02) || (y < h_ - 1 && attr_[I(x, y + 1)] == 0x02)); };
      float left = cell_h_[I(l - 1, y)], right = cell_h_[I(r + 1, y)];
      if (down - up < 9 || !foot(l) || !foot(r) || std::fabs(left - right) > kLevel / 2) continue;
      float top = std::min(left, right) + std::min(seam - l, r + 1 - seam) * kLevel / 2;
      for (int x : { seam - 1, seam }) cell_h_[I(x, y)] = top, known[I(x, y)] = 1;
    }
  }
  // The camera never looks beyond the area. A wall at its left or right border that has its
  // foot inside climbs up to the border, whatever lies on the other side.
  // All of that is not true for the open overworld, where the rock goes on as it is drawn.
  std::vector<std::pair<int, float>> risen;
  std::vector<uint8_t> closed(h_ * 2, 0);  // rows where nothing beyond the left, the right border counts
  for (int side = 0; side < 2 && !s.open_world; side++) {
    const int d = side ? -1 : 1, edge = side ? w_ - 1 - kHd2dMargin : (int)kHd2dMargin;
    auto wall = [&](int x, int y) {
      int i = I(x, y);
      return !known[i] && deck_[i] < 0 && (rock(i) || (attr_[i] >= 0x18 && attr_[i] <= 0x1b));
    };
    for (int y = kHd2dMargin; y < h_ - kHd2dMargin; y++) {
      int start = y;
      bool rises = false;
      const size_t before = risen.size();
      for (; y < h_ - kHd2dMargin && wall(edge, y); y++) {
        int cells = 1;
        while (cells < 16 && wall(edge + d * cells, y)) cells++;
        int foot = edge + d * (cells - 1), open = foot + d;
        auto upright = [&](int k) { return attr_[I(foot, k)] == 0x02 && plain[I(open, k)] >= 0; };
        if (cells < 3 || cells >= 16 || !upright(y) || !(upright(y - 1) || upright(y + 1))) continue;
        risen.push_back({ I(edge, y), cell_h_[I(open, y)] + std::min(cells / 2, 5) * kLevel });
        rises = true;
      }
      // The end of a low front has an upright foot as well, but it is short.
      if (y - start < 9) risen.resize(before), rises = false;
      if (rises) std::fill(closed.begin() + side * h_ + start, closed.begin() + side * h_ + y, 1);
    }
  }
  // Whatever rock reaches the left or right border ends there: nobody ever sees how it goes on.
  for (int y = kHd2dMargin; y < h_ - kHd2dMargin && !s.open_world; y++) {
    const int l = I(kHd2dMargin, y), r = I(w_ - 1 - kHd2dMargin, y);
    if (!known[l] && deck_[l] < 0) closed[y] = 1;
    if (!known[r] && deck_[r] < 0) closed[h_ + y] = 1;
  }
  for (auto &p : risen) cell_h_[p.first] = p.second, known[p.first] = 1;
  Paint(s);
  FindCrests(known);
  // The same goes for walls seen from the side that reach the upper border, and for those
  // that begin right below a ledge: the ledge is only drawn over them.
  cut_.assign(n, 0), step_.assign(n, 0);
  auto upright = [&](int x, int y, float least) {  // do the grooves of this rock run up and down rather than across?
    const int line = w_ * 8;
    int down = 0, across = 0;
    for (int py = y * 8; py < std::min(y + 5, h_ - 1) * 8; py++)
      for (int px = x * 8; px < x * 8 + 8 && x < w_ - 1; px++)
        down += paint_[py * line + px] == paint_[(py + 4) * line + px], across += paint_[py * line + px] == paint_[py * line + px + 4];
    return down > across * least;
  };
  for (int y = kHd2dMargin; y < h_ - kHd2dMargin; y++) {
    for (int x = 0; x < w_; x++) {
      const int i = I(x, y), up = i - w_;
      if (deck_[i] >= 0 || deck_[up] >= 0 || kind_[i] == kStairs || (y > kHd2dMargin && attr_[up] != 0x29)) continue;
      const bool ledge = attr_[up] == 0x29;
      if (known[i] ? ledge && plain[i] >= 0 : rock(i) && upright(x, y, ledge ? 0.9f : 1.5f)) cut_[i] = 1, step_[up] = ledge;
    }
  }
  // Below Death Mountain the map goes on with land that has nothing to do with the chasm.
  // The walls at its lower border keep falling as steeply as those whose foot is drawn.
  bool abyss = false;
  abyss_ = -1;
  {
    const int last = h_ - 1 - kHd2dMargin;
    float chasm = 1e9f;
    for (int x = kHd2dMargin; x < w_ - kHd2dMargin; x++)
      if (plain[I(x, last)] >= 0 && cell_h_[I(x, last)] < chasm) chasm = cell_h_[I(x, last)], abyss_ = I(x, last);
    const int corner = from_[I(kHd2dMargin, last)];
    const bool mountain = corner / 512 == 127 && corner % 512 >= 192 && corner % 512 < 448;
    for (int x = 0; x < w_ && mountain && chasm < 1e9f; x++) {
      const int i = I(x, last), from = from_[i];
      if (from / 512 != 127 || from % 512 < 192 || from % 512 >= 448) continue;
      cut_[i + w_] = 1, abyss = true;
      if (plain[i] >= 0 || deck_[i] >= 0 || !rock(i)) continue;
      int rows = 1;
      while (rows < 10 && plain[i - rows * w_] < 0) rows++;
      const int top = i - rows * w_;
      if (plain[top] < 0 || cell_h_[top] < chasm + 8) continue;
      cell_h_[i] = std::max(chasm, cell_h_[top] - (rows - 0.5f) * 5.25f), known[i] = 1;
    }
  }
  // The wall behind a landing stage is one even slope from its upper edge down to the water, and
  // the ladder is only drawn on it. Its known heights keep the rock beside it in the same plane.
  for (const Stage &p : stages_) {
    if (p.rows == 0) continue;
    const int top = p.first - p.rows * w_, all = p.rows + 2;
    if (top < w_) continue;
    const float high = cell_h_[top - w_], low = cell_h_[p.first + 2 * w_] - 5;
    for (int k = 0; k < all; k++)
      for (int c = top + k * w_; c < top + k * w_ + 4; c++) cell_h_[c] = high + (low - high) * (k + 0.5f) / all, known[c] = 1, ladder_[c] = (int)(&p - stages_.data());
  }
  // Neighbours of a cell of rock, but not across such a border.
  if (!abyss) abyss_ = -1;
  auto beside = [&](int i, auto &&visit) {
    int x = i % w_, y = i / w_;
    auto apart = [&](int d) {
      int o = d % w_;
      if (cut_[i] ? d == i - w_ : d == i + w_ && cut_[d]) return true;
      return (closed[y] && std::min(x, o) == kHd2dMargin - 1 && std::max(x, o) == kHd2dMargin) ||
             (closed[h_ + y] && std::min(x, o) == w_ - 1 - kHd2dMargin && std::max(x, o) == w_ - kHd2dMargin);
    };
    around(i, [&](int d) { if (!apart(d)) visit(d); });
  };
  // 5. What is left are the cliffs. Between their upper edge and their foot they fall
  // evenly in whatever direction they face, so that the heights follow the drawn grooves
  // around every corner.
  free.clear(), queue.clear();
  for (int i = 0; i < n; i++)
    if (known[i]) queue.push_back(i);
  for (size_t q = 0; q < queue.size(); q++)
    beside(queue[q], [&](int d) { if (!known[d]) known[d] = 1, cell_h_[d] = cell_h_[queue[q]], free.push_back(d), queue.push_back(d); });
  auto settle = [&](int rounds) {
    for (int iter = 0; iter < rounds; iter++) {
      for (int i : free) {
        float s = 0, t = 0;
        // A wall meets the water right at the edge of the cell, half as far away as other cells.
        beside(i, [&](int d) {
          if (kind_[d] == kWater && ladder_[d] < 0) s += 2 * (cell_h_[d] - 5), t += 2;
          else s += cell_h_[d], t++;
        });
        if (t == 0) continue;
        cell_h_[i] += 1.8f * (s / t - cell_h_[i]);
      }
      level_treads();
    }
  };
  settle(100);
  // Now it is known which side of the rock is up. The drawn edge runs through the middle
  // of the outermost cells of rock: their inner part belongs to the plain.
  FindLips(s);
  free.erase(std::remove_if(free.begin(), free.end(), [&](int i) { return lip_[i] >= 16; }), free.end());
  settle(100);

  // The walls of the dark world are heaps of stones without grooves. The middle between the
  // highest and the lowest neighbour spreads the fall evenly over their whole width.
  for (int iter = 0; iter < 80 && dark_world; iter++) {
    for (size_t k = 0; k < free.size(); k++) {
      int i = free[iter & 1 ? free.size() - 1 - k : k];
      float low = 1e9f, high = -1e9f;
      beside(i, [&](int d) {
        const float h = kind_[d] == kWater && ladder_[d] < 0 ? 2 * (cell_h_[d] - 5) - cell_h_[i] : cell_h_[d];
        low = std::min(low, h), high = std::max(high, h);
      });
      if (low > high) continue;
      cell_h_[i] = (low + high) / 2;
    }
    level_treads();
  }
  // In the light world every drawn groove keeps its height all along, however different the ends of the wall are.
  if (!dark_world) FollowGrooves(free, [&](int a, int b) {
    int ax = a % w_, bx = b % w_, ay = a / w_, by = b / w_;
    if (ay != by && cut_[ay > by ? a : b]) return false;
    for (int y : { ay, by })
      if ((closed[y] && std::min(ax, bx) == kHd2dMargin - 1 && std::max(ax, bx) == kHd2dMargin) ||
          (closed[h_ + y] && std::min(ax, bx) == w_ - 1 - kHd2dMargin && std::max(ax, bx) == w_ - kHd2dMargin)) return false;
    return true;
  }, level_treads);

  // The corners of open cells belong to the plain, so that it is level up to its edge.
  // Water lies a little lower than its shore. Stairs win over the rock beside them.
  // Plants that stand in the water with nothing around them grow out of it.
  afloat_.assign(n, 0);
  auto swamp = [&](int i) {  // the plants there have colours of their own, some count as rock and some touch the shore
    const int tile = s.words[i] & 0x3ff;
    return s.dark_world && from_[i] >= 0 && from_[i] % 512 < 128 && from_[i] / 512 >= 384 && (attr_[i] == 0x02 || attr_[i] == 0x42) &&
           (s.words[i] >> 10 & 7) == 6 && tile >= 0x100 && tile < 0x140;
  };
  auto plant = [&](int i) { return IsObject(kind_[i]) || swamp(i); };
  for (int i = 0; i < n; i++) {
    if (afloat_[i] || !plant(i)) continue;
    std::vector<int> all(1, i);
    bool alone = true;
    float level = 1e9f;
    afloat_[i] = 1;
    for (size_t q = 0; q < all.size(); q++)
      around(all[q], [&](int d) {
        if (kind_[d] == kWater) level = cell_h_[d];
        else if (!plant(d)) alone &= swamp(all[q]);
        else if (!afloat_[d]) afloat_[d] = 1, all.push_back(d);
      });
    alone = alone && level < 1e8f && (all.size() <= 64 || swamp(i));
    for (int c : all) {
      afloat_[c] = alone ? 1 : 2;
      if (alone) cell_h_[c] = level, plains_[c] = c;
    }
  }
  for (uint8_t &a : afloat_) a = a == 1;

  ground_.assign((w_ + 1) * (h_ + 1), 0.0f), sea_.assign((w_ + 1) * (h_ + 1), 1e9f);
  std::vector<uint8_t> firm((w_ + 1) * (h_ + 1), 0);
  for (int y = 0; y <= h_; y++) {
    for (int x = 0; x <= w_; x++) {
      float s[4] = {}, c[4] = {};
      for (int dy = -1; dy <= 0; dy++) {
        for (int dx = -1; dx <= 0; dx++) {
          int cx = x + dx, cy = y + dy;
          if (cx < 0 || cy < 0 || cx >= w_ || cy >= h_) continue;
          // At a closed border only the inner side counts.
          bool outer = (closed[cy] && x == kHd2dMargin && dx < 0) || (closed[h_ + cy] && x == w_ - kHd2dMargin && dx == 0);
          const bool brink = abyss && y == h_ - kHd2dMargin;
          if (outer || (brink ? dy == 0 : dy < 0 && y < h_ && cut_[I(cx, y)])) continue;
          int i = I(cx, cy);
          int k = deck_[i] >= 0 || ladder_[i] >= 0 ? 0 : kind_[i] == kWater || afloat_[i] || stage_[i] >= 0 ? 1 : plains_[i] >= 0 ? 3 : kind_[i] == kStairs ? 2 : 0;
          s[k] += cell_h_[i] - (k == 1 ? 5.0f : 0.0f), c[k]++;
          if (brink && k == 0 && plains_[i - w_] < 0) s[k] += std::max(std::min((cell_h_[i] - cell_h_[i - w_]) / 2, 0.0f), -4.0f);
        }
      }
      int k = c[3] > 0 ? 3 : c[2] > 0 ? 2 : c[1] > 0 ? 1 : 0;
      if (c[k] == 0) continue;
      firm[V(x, y)] = k == 3 || k == 1 || inner_[V(x, y)];
      ground_[V(x, y)] = k == 0 && inner_[V(x, y)] ? top_[V(x, y)] : s[k] / c[k];
      if (k > 0) inner_[V(x, y)] = k == 3;
      if (c[1] > 0 && c[3] > 0 && std::fabs(s[1] / c[1] + kSink - ground_[V(x, y)]) < 1) sea_[V(x, y)] = s[1] / c[1];
      if (falls_ && c[1] > 0 && c[3] > 0 && ground_[V(x, y)] - s[1] / c[1] > -2) sea_[V(x, y)] = ground_[V(x, y)] - kSink;  // right where its bank ends, or a crack shows
    }
  }
  if (falls_) {  // the water bends over the edge, falls steeply and ends where the foam is drawn
    auto fall = [&](int i) { const int t = s.words[i] & 0x3ff; return kind_[i] == kCliff && t >= 0x1ca && t <= 0x1cc; };
    for (int x = 0; x < w_; x++)
      for (int y = 1; y + 4 < h_; y++) {
        if ((s.words[I(x, y)] & 0x3ff) != 0x1ca || !fall(I(x, y)) || !fall(I(x, y + 3))) continue;
        const float up = cell_h_[I(x, y - 1)] - 5, low = cell_h_[I(x, y + 4)] - 5;
        static const float kPart[5] = { 1, 1, 0.5f, 0.06f, 0 };
        feet_.push_back({ (float)(x0_ + x * 8), low, (float)(y0_ + (y + 4) * 8 + 1) });
        for (int k = 0; k < 5; k++)
          for (int side = 0; side < 2; side++) ground_[V(x + side, y + k)] = low + (up - low) * kPart[k];
      }
  }
  // A wall must not stand out over its own foot, or it hides who climbs a ladder there. It falls by
  // at most one pixel for each pixel of the drawing; what is too much goes into the rows above.
  // A stretch of wall with one foot line moves as a whole or not at all, else its drawing gets crooked.
  for (int y = h_ - 1; y > 0; y--) {
    auto wall = [&](int x) { return x <= w_ && !firm[V(x, y)] && firm[V(x, y + 1)] && ground_[V(x, y)] > ground_[V(x, y + 1)] + 1; };
    for (int x = 0, end; x <= w_; x = end + 1) {
      for (end = x; wall(end);) end++;
      std::vector<int> ups;
      for (int c = x; c < end; c++) {
        const float foot = ground_[V(c, y + 1)];
        float most = 0;
        int up = y;
        for (; up > 0 && !firm[V(c, up)] && ground_[V(c, up)] > foot + (y + 1 - up) * kCell; up--)
          most = std::max(most, ground_[V(c, up)] - foot - (y + 1 - up) * kCell);
        if (most > kCell || ground_[V(c, up)] > foot + (y + 1 - up) * kCell) break;  // a steep cliff, its shape is meant
        ups.push_back(up);
      }
      if ((int)ups.size() < end - x) continue;
      for (int c = x; c < end; c++)
        for (int r = y; r > ups[c - x]; r--) ground_[V(c, r)] = std::min(ground_[V(c, r)], ground_[V(c, y + 1)] + (y + 1 - r) * kCell);
    }
  }
  for (Deck &d : decks_) {
    // Where one end lies beyond the edge of this map the other one tells the height.
    int mx = (d.x0 + d.x1 + 1) / 2, my = (d.y0 + d.y1 + 1) / 2;
    int before = d.across ? (d.x0 > 0 ? I(d.x0 - 1, my) : -1) : (d.y0 > 0 ? I(mx, d.y0 - 1) : -1);
    int after = d.across ? (d.x1 + 1 < w_ ? I(d.x1 + 1, my) : -1) : (d.y1 + 1 < h_ ? I(mx, d.y1 + 1) : -1);
    if (before < 0) before = after;
    if (after < 0) after = before;
    if (before >= 0) d.start = cell_h_[before], d.end = cell_h_[after];
    if (d.ropes)  // the rim of the rock leaves a gap for it
      for (int y = d.y0; y <= d.y1 + 1; y++)
        for (int x = d.x0; x <= d.x1 + 1; x++) ground_[V(x, y)] = std::min(ground_[V(x, y)], DeckHeight(d, (float)x, (float)y) - 1);
  }
}

// The way into the swamp palace: a boardwalk and leaves that lie flat on the water.
bool Terrain::Plate(const Hd2dScene &s, int i) const {
  const int tile = s.words[i] & 0x3ff;
  return s.dark_world && from_[i] >= 0 && from_[i] % 512 < 128 && from_[i] / 512 >= 384 &&
         (tile == 0xed || tile == 0x15d || (tile >= 0x10c && tile <= 0x12d && (tile & 15) >= 12 && (tile & 15) <= 13));
}

// Ground at the water is rounded off, right down to the line where the drawing begins to be
// water. Finds for every cell near it how far each corner of its pixels lies below the plain.
void Terrain::RaiseBorderWall() {
  const int corner = from_[I(kHd2dMargin, kHd2dMargin)];
  const Behind *wall = nullptr;
  for (const Behind &b : kBehind)
    if (corner == b.area_y * 512 + b.area_x) wall = &b;
  if (!wall) return;
  const bool whole = wall->right - wall->left >= w_ - 2 * kHd2dMargin;
  const int left = whole ? 0 : wall->left - wall->area_x + kHd2dMargin, right = whole ? w_ : wall->right - wall->area_x + kHd2dMargin;
  // As high as it is drawn, counted from the open ground at its foot.
  const float kRise = 7;  // per row, one more would lean over
  const int top = kHd2dMargin, limit = 13;  // further down begins the wall at the side
  auto front = [&](int i) { return kind_[i] == kRoof || kind_[i] == kFace || kind_[i] == kWall || kind_[i] == kTop; };  // caves in the wall
  auto open = [&](int i) { return plains_[i] >= 0 && !front(i); };
  std::vector<int> foot(w_ + 1, -1);
  for (int x = std::max(left, (int)kHd2dMargin); x <= std::min(right, w_ - kHd2dMargin); x++)
    for (int y = top; y < top + limit && foot[x] < 0; y++)
      if (open(I(x, y)) && open(I(x - 1, y))) foot[x] = y;
  const int kSide = 4;  // columns in which it comes down again beside its end
  for (int x = std::max(left - kSide, 0); x <= std::min(right + kSide, w_); x++) {
    const int beside = std::max({ left - x, x - right, 0 });
    int near = x;  // where the wall turns to the side it goes on like in the next column with a foot
    for (int d = 0; d <= w_ && foot[near] < 0; d++) near = x - d >= 0 && foot[x - d] >= 0 ? x - d : x + d <= w_ && foot[x + d] >= 0 ? x + d : near;
    if (foot[near] < 0) return;
    const float low = ground_[V(near, foot[near])];
    for (int y = 0; y < foot[near]; y++) {
      const float h = low + (foot[near] - std::max(y, top)) * kRise - beside * 14;
      float &g = ground_[V(x, y)];
      g = near == x ? h : std::max(g, h);
      if (x < w_ && !beside && front(I(x, y))) kind_[I(x, y)] = kCliff, patch_[I(x, y)] = -1, plains_[I(x, y)] = -1;
    }
  }
}

void Terrain::FindBanks(const Hd2dScene &s) {
  const int n = w_ * h_, line = w_ * 8;
  // Falls by at most one pixel for each pixel of the drawing, more would make it overhang.
  static const float kRound[kReach + 1] = { kSink, 4, 3, 2, 1.2f, 0.6f, 0.2f, 0 };
  bank_.assign(n, -1), banks_.clear(), cone_.assign(n, 0);
  auto rgb = [&](int i, int c) { return (int)(s.look[i] ? s.looks[s.look[i] - 1].colours : s.falls ? s.full_colours : s.cgram)[c]; };
  auto depth = [&](int i) { return !s.falls && (from_[i] < 0 || (from_[i] % 512 >= 192 && from_[i] / 512 < 64)); };  // clouds below Death Mountain
  auto wet = [&](int i) { return (kind_[i] == kWater || afloat_[i]) && !depth(i); };
  std::vector<int> colours;
  for (int i = 0; i < n; i++) {
    const int tile = s.words[i] & 0x3ff;
    if (!wet(i) || afloat_[i] || (tile != 0x1b4 && tile != 0x1fe && (tile < 0x1d6 || tile > 0x1da))) continue;
    for (int k = 0; k < 64; k++) {
      const int c = paint_[((i / w_) * 8 + (k >> 3)) * line + (i % w_) * 8 + (k & 7)];
      if (c && std::find(colours.begin(), colours.end(), rgb(i, c)) == colours.end()) colours.push_back(rgb(i, c));
    }
  }
  const float even = s.falls ? 6 : 1;
  auto near = [&](int i, int far, auto &&test) {
    for (int y = std::max(i / w_ - far, 0); y <= std::min(i / w_ + far, h_ - 1); y++)
      for (int x = std::max(i % w_ - far, 0); x <= std::min(i % w_ + far, w_ - 1); x++)
        if (test(I(x, y))) return true;
    return false;
  };
  auto land = [&](int i) { return plains_[i] >= 0 && !afloat_[i] && !Plate(s, i) && kind_[i] != kWater && kind_[i] != kStairs && deck_[i] < 0 && stage_[i] < 0 && !depth(i); };
  // Which pixels of the drawing are water? Those of water cells and those around them that look like it.
  std::vector<uint8_t> water(line * h_ * 8, 0);
  std::vector<int> cells;
  for (int i = 0; i < n; i++) {
    const bool all = wet(i), some = !all && land(i) && near(i, 1, [&](int d) { return wet(d) && std::fabs(cell_h_[d] - cell_h_[i]) < even; });
    if (some || (land(i) && near(i, 2, [&](int d) { return wet(d) && std::fabs(cell_h_[d] - cell_h_[i]) < even; }))) cells.push_back(i);
    if (!all && !some) continue;
    for (int k = 0; k < 64; k++) {
      const int at = ((i / w_) * 8 + (k >> 3)) * line + (i % w_) * 8 + (k & 7), c = paint_[at];
      water[at] = all || (c && std::find(colours.begin(), colours.end(), rgb(i, c)) != colours.end());
      if (s.falls && c) {  // its water is drawn with other tiles; the two darkest blues are the edge of the bank, like the earth at other ponds
        const int blue = rgb(i, c) >> 10 & 31, green = rgb(i, c) >> 5 & 31;
        water[at] |= blue > green + 3 && green > 8;
      }
    }
  }
  RoundOff(cells, water, kRound);
}

// Fine heights for cells near marked pixels of the drawing: how far they lie below the ground,
// for each whole pixel of distance to the next marked one.
void Terrain::RoundOff(const std::vector<int> &cells, const std::vector<uint8_t> &marked, const float *drops) {
  const int line = w_ * 8;
  auto is_marked = [&](int x, int y) { return x >= 0 && y >= 0 && x < line && y < h_ * 8 && marked[y * line + x]; };
  for (int i : cells) {
    const int px = i % w_ * 8, py = i / w_ * 8, wide = 9 + 2 * kReach;
    bool at[9 + 2 * kReach][9 + 2 * kReach];  // corners that touch marked pixels
    bool any = false;
    for (int y = 0; y < wide; y++)
      for (int x = 0; x < wide; x++) {
        const int cx = px + x - kReach, cy = py + y - kReach;
        any |= at[y][x] = is_marked(cx - 1, cy - 1) || is_marked(cx, cy - 1) || is_marked(cx - 1, cy) || is_marked(cx, cy);
      }
    if (!any && drops[kReach] == 0) continue;
    // First the way up or down to the next such corner, then the shortest one over all columns.
    int away[9][9 + 2 * kReach];
    for (int y = 0; y < 9; y++)
      for (int x = 0; x < wide; x++) {
        int d = 0;
        while (d < kReach && !at[y + kReach + d][x] && !at[y + kReach - d][x]) d++;
        away[y][x] = d * d;
      }
    std::array<float, 81> drop;
    float most = 0;
    for (int k = 0; k < 81; k++) {
      int best = kReach * kReach;
      for (int x = -kReach; x <= kReach; x++) best = std::min(best, x * x + away[k / 9][k % 9 + kReach + x]);
      const float d = std::sqrt((float)best);
      const int a = std::min((int)d, kReach - 1);
      drop[k] = drops[a] + (drops[a + 1] - drops[a]) * (d - a), most = std::max(most, std::fabs(drop[k]));
    }
    if (most > 0) bank_[i] = (int)banks_.size(), banks_.push_back(drop);
  }
}

// The thickets of the woods lie a little higher than the paths, with the same round rim as the
// puddles. Trees whose foot is in a thicket stand up there with it.
void Terrain::FindThickets(const Hd2dScene &s) {
  static const float kRise[kReach + 1] = { 0, -1, -2, -3, -3.8f, -4.4f, -4.8f, -kSink };
  static const float kLeafy[kReach + 1] = { 0, -2, -3.6f, -5, -6.2f, -7.2f, -8, -8.5f };
  static const uint16_t kLight[] = { 0x100, 0x101, 0x102, 0x103, 0x110, 0x111, 0x112, 0x113, 0x120, 0x121, 0x123, 0x124, 0x125, 0x12a, 0x12b, 0x130, 0x131, 0x134, 0x135, 0x13a, 0x13b, 0x13c, 0x13d };
  static const uint16_t kDark[] = { 0x105, 0x107, 0x108, 0x109, 0x117, 0x118, 0x119, 0x128, 0x129, 0x12c, 0x136, 0x137, 0x138, 0x139, 0x145 };
  const int n = w_ * h_, line = w_ * 8;
  enum { kLow, kThick, kTree };
  std::vector<uint8_t> what(n, kLow);
  // Beside the woods their rim is in sight of the map as well, but its thickets must not go on below the trees here.
  const bool woods = InWoods(I(kHd2dMargin, kHd2dMargin));
  std::vector<int> cells;
  for (int i = 0; i < n; i++) {
    const int tile = s.words[i] & 0x3ff;
    if (forest_[i]) what[i] = kThick;
    if (!woods || !InWoods(i) || (s.words[i] >> 10 & 7) != (s.dark_world ? 7 : 4)) continue;
    if (s.dark_world ? std::find(std::begin(kDark), std::end(kDark), tile) != std::end(kDark) : std::find(std::begin(kLight), std::end(kLight), tile) != std::end(kLight)) what[i] = kThick;
  }
  for (int c : tree_cells_) what[c] = kTree;
  for (const Log &t : logs_)  // paths lead through them
    for (int y = t.top - 2; y < t.front + 3; y++)
      for (int x = t.x; x < t.x + 6; x++) what[I(x, y)] = kLow;
  for (const RibCage &t : rib_cages_)
    for (int y = t.top; y < t.last + 2; y++)
      for (int x = t.x; x < t.x + 6; x++) what[I(x, y)] = kLow;
  for (const Skull &t : skulls_) {
    const int side = t.cells ? 2 : 0, wide = t.cells ? 8 : 4, high = t.cells ? t.cells : t.kind == kOpenSkull ? 6 : 4;
    for (int y = t.y; y < t.y + high; y++)
      for (int x = t.x - side; x < t.x + wide + side; x++)
        if (what[I(x, y)] == kTree) what[I(x, y)] = kLow;
  }
  // Below a tree the ground goes on like in the nearest cell beside it.
  std::vector<int> next;
  std::vector<uint8_t> known(n, 0);
  for (int kind : { (int)kThick, (int)kLow })
    for (int i = 0; i < n; i++)
      if (what[i] == kind && woods && InWoods(i)) next.push_back(i), known[i] = 1;
  for (size_t k = 0; k < next.size(); k++) {
    const int i = next[k], x = i % w_, y = i / w_;
    const int beside[4] = { x > 0 ? i - 1 : i, x + 1 < w_ ? i + 1 : i, y > 0 ? i - w_ : i, y + 1 < h_ ? i + w_ : i };
    for (int c : beside)
      if (!known[c] && what[c] == kTree) known[c] = 1, next.push_back(c), what[c] = what[i] == kLow ? kLow : kTree;
  }
  for (int c : tree_cells_)
    if (!known[c]) what[c] = kLow;  // outside of the woods they stand on level ground
  std::vector<uint8_t> low(line * h_ * 8, 0);
  auto lawn = [&](int c) { const int rgb = s.full_colours[c] & 0x7fff; return !(c & 15) || rgb == (9 | 19 << 5 | 9 << 10) || rgb == (6 | 14 << 5 | 6 << 10); };
  for (int i = 0; i < n; i++) {
    if (what[i] != kLow && bank_[i] < 0) cells.push_back(i);
    for (int k = 0; k < 64; k++) {
      const int at = ((i / w_) * 8 + (k >> 3)) * line + (i % w_) * 8 + (k & 7);
      low[at] = what[i] == kLow || (what[i] == kThick && (!paint_[at] || (forest_[i] && lawn(paint_[at]))));
    }
  }
  RoundOff(cells, low, s.falls ? kLeafy : kRise);
}

// Broad flat rocks: a level top inside of a light line, from there down to the dark outline.
// The round cones on the mountain have a small top around the light spot instead.
// They use the same fine heights as the banks, only upwards.
void Terrain::FindSlabs(const Hd2dScene &s) {
  const int n = w_ * h_, line = w_ * 8;
  auto tile = [&](int i) { return s.words[i] & 0x3ff; };
  auto part = [&](int i) {
    static const int kTiles[] = { 0x108, 0x135, 0x146, 0x147, 0x157, 0x15a, 0x1a5, 0x1a6, 0x1a7, 0x1b5, 0x1b6, 0x1b7 };
    const int a = attr_[i];
    return (a == 0x01 || a == 0x02 || (a >= 0x10 && a <= 0x13) || (a >= 0x18 && a <= 0x1b)) && std::find(std::begin(kTiles), std::end(kTiles), tile(i)) != std::end(kTiles);
  };
  auto rgb = [&](int x, int y) {  // -1 for bare ground
    const int c = paint_[y * line + x], i = I(x / 8, y / 8);
    return c ? (int)(s.look[i] ? s.looks[s.look[i] - 1].colours : s.cgram)[c] : -1;
  };
  std::vector<uint8_t> seen(n, 0);
  for (int first = 0; first < n; first++) {
    const int fx = first % w_, fy = first / w_;
    const bool cone = tile(first) == 0x4a && attr_[first] == 0x01 && fx >= 2 && fx + 3 < w_ && fy >= 1 && fy + 4 < h_ &&
                      tile(first + 1) == 0x4a && tile(first + w_) == 0x4b && tile(first + w_ + 1) == 0x4b;
    if (seen[first] || (!cone && (tile(first) != 0x1b5 || !part(first)))) continue;
    const float full = cone ? 31 : 10;
    std::vector<int> cells(1, first);
    if (cone) {
      cells.clear(), seen[first + 1] = 1;
      for (int y = fy - 1; y <= fy + 4; y++)
        for (int x = fx - 2; x <= fx + 3; x++)
          if (attr_[I(x, y)]) cells.push_back(I(x, y));
    }
    int x0 = w_, y0 = h_, x1 = 0, y1 = 0;
    seen[first] = 1;
    for (size_t q = 0; q < cells.size(); q++) {
      const int x = cells[q] % w_, y = cells[q] / w_;
      x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = std::max(y1, y);
      for (int yy = std::max(y - 1, 0); !cone && yy <= std::min(y + 1, h_ - 1); yy++)
        for (int xx = std::max(x - 1, 0); xx <= std::min(x + 1, w_ - 1); xx++)
          if (!seen[I(xx, yy)] && part(I(xx, yy))) seen[I(xx, yy)] = 1, cells.push_back(I(xx, yy));
    }
    // Every pixel is ground around it (1), its top (2) or its side (0). One pixel more on each side.
    const int wide = (x1 - x0 + 1) * 8 + 2, high = (y1 - y0 + 1) * 8 + 2;
    std::vector<uint8_t> kind(wide * high, 1), inside(wide * high, 0);
    for (int c : cells)
      for (int k = 0; k < 64; k++) inside[((c / w_ - y0) * 8 + (k >> 3) + 1) * wide + (c % w_ - x0) * 8 + (k & 7) + 1] = 1;
    auto colour = [&](int p) { return rgb(p % wide - 1 + x0 * 8, p / wide - 1 + y0 * 8); };
    std::vector<int> queue;
    int light = -1, best = -1;  // the colour of the line is the brightest one
    for (int p = 0; p < wide * high; p++) {
      if (!inside[p]) continue;
      const int c = colour(p), sum = c < 0 ? -1 : (c & 31) + (c >> 5 & 31) + (c >> 10 & 31);
      kind[p] = c < 0 ? 1 : 0;
      if (sum > best) best = sum, light = c;
    }
    auto spread = [&](uint8_t mark, auto &&passes) {
      for (size_t q = 0; q < queue.size(); q++)
        for (int d : { queue[q] - 1, queue[q] + 1, queue[q] - wide, queue[q] + wide })
          if (d >= 0 && d < wide * high && inside[d] && kind[d] == 0 && passes(colour(d))) kind[d] = mark, queue.push_back(d);
    };
    for (int p = 0; p < wide * high; p++)
      if (inside[p] && kind[p] == 1) queue.push_back(p);
    spread(1, [&](int c) { return std::max({ c & 31, c >> 5 & 31, c >> 10 & 31 }) > 8; });  // the shadow on the lawn, up to the outline
    queue.clear();
    if (cone)
      for (int p = 0; p < wide * high; p++) {
        const int dx = (p % wide - 1 + x0 * 8) * 2 + 1 - (fx + 1) * 16, dy = (p / wide - 1 + y0 * 8) * 2 + 1 - (fy * 8 + 7) * 2;
        if (inside[p] && kind[p] == 0 && dx * dx + dy * dy <= 64) kind[p] = 2;
      }
    for (int c : cells)
      if (tile(c) == 0x1b5) {
        const int p = ((c / w_ - y0) * 8 + 5) * wide + (c % w_ - x0) * 8 + 5;
        if (kind[p] == 0 && colour(p) != light) kind[p] = 2, queue.push_back(p);
      }
    spread(2, [&](int c) { return c != light; });
    const std::vector<uint8_t> flood(kind);
    for (int p = wide + 1; p < wide * (high - 1) - 1; p++)
      if (inside[p] && !cone && kind[p] == 0 && colour(p) == light)
        for (int d : { p - 1, p + 1, p - wide, p + wide, p - wide - 1, p - wide + 1, p + wide - 1, p + wide + 1 })
          if (flood[d] == 2) kind[p] = 2;
    // How far is it from each corner of a pixel to the ground and to the top?
    const int across = wide - 1, down = high - 1, kFar = 32;
    std::vector<float> away[2];
    for (int k = 0; k < 2; k++) {
      std::vector<int> column(across * down);
      auto touches = [&](int x, int y) {
        const int p = y * wide + x;
        return kind[p] == k + 1 || kind[p + 1] == k + 1 || kind[p + wide] == k + 1 || kind[p + wide + 1] == k + 1;
      };
      for (int x = 0; x < across; x++) {
        int d = kFar;
        for (int y = 0; y < down; y++) d = touches(x, y) ? 0 : std::min(d + 1, kFar), column[y * across + x] = d;
        d = kFar;
        for (int y = down - 1; y >= 0; y--) d = std::min(column[y * across + x], std::min(d + 1, kFar)), column[y * across + x] = d;
      }
      away[k].resize(across * down);
      for (int y = 0; y < down; y++)
        for (int x = 0; x < across; x++) {
          int least = kFar * kFar;
          for (int xx = std::max(x - kFar, 0); xx <= std::min(x + kFar, across - 1); xx++) {
            const int d = column[y * across + xx];
            least = std::min(least, (xx - x) * (xx - x) + d * d);
          }
          away[k][y * across + x] = std::sqrt((float)least);
        }
    }
    // One that lies across the border of two areas is no hill: its ground is that around it.
    std::vector<float> rim;
    std::vector<int> corners;
    for (int c : cells)
      for (int v : { V(c % w_, c / w_), V(c % w_ + 1, c / w_), V(c % w_, c / w_ + 1), V(c % w_ + 1, c / w_ + 1) }) corners.push_back(v);
    for (int x = std::max(x0 - 1, 0); x <= std::min(x1 + 2, w_); x++) rim.push_back(ground_[V(x, std::max(y0 - 1, 0))]), rim.push_back(ground_[V(x, std::min(y1 + 2, h_))]);
    std::nth_element(rim.begin(), rim.begin() + rim.size() / 2, rim.end());
    const float level = rim[rim.size() / 2];
    for (int v : corners)
      if (std::fabs(ground_[v] - level) > 6) ground_[v] = level;
    for (int c : cells) {
      std::array<float, 81> drop;
      for (int k = 0; k < 81; k++) {
        const int at = ((c / w_ - y0) * 8 + k / 9) * across + (c % w_ - x0) * 8 + k % 9;
        const float out = away[0][at], in = away[1][at];
        drop[k] = in == 0 ? -full : -full * out / (out + in);
      }
      bank_[c] = (int)banks_.size(), banks_.push_back(drop), cone_[c] = cone;
    }
  }
}

// The drawing of the whole map, one byte for each pixel: colours * 16 + colour, 0 for transparent.
void Terrain::Paint(const Hd2dScene &s) {
  const int line = w_ * 8;
  paint_.resize(line * h_ * 8);
  for (int i = 0; i < w_ * h_; i++) {
    const uint16_t word = s.words[i];
    const uint16_t *tile = (s.look[i] ? s.looks[s.look[i] - 1].chars : s.vram + s.bg_tile_addr) + (word & 0x3ff) * 16;
    const uint8_t colours = (word >> 10 & 7) * 16;
    for (int y = 0; y < 8; y++) {
      const int py = word & 0x8000 ? 7 - y : y, a = tile[py], b = tile[py + 8];
      uint8_t *out = &paint_[((i / w_) * 8 + y) * line + (i % w_) * 8];
      for (int x = 0; x < 8; x++) {
        const int k = word & 0x4000 ? x : 7 - x;
        const int c = (a >> k & 1) | (a >> (k + 8) & 1) << 1 | (b >> k & 1) << 2 | (b >> (k + 8) & 1) << 3;
        out[x] = c ? colours + c : 0;
      }
    }
  }
  sand_ = -1;
  const uint16_t *tile = s.vram + s.bg_tile_addr + 0xba * 16;  // bare ground
  int count[16] = {};
  for (int k = 0; k < 64; k++) count[(tile[k >> 3] >> (k & 7) & 1) | (tile[k >> 3] >> ((k & 7) + 8) & 1) << 1 | (tile[(k >> 3) + 8] >> (k & 7) & 1) << 2 | (tile[(k >> 3) + 8] >> ((k & 7) + 8) & 1) << 3]++;
  sand_ = (int)(std::max_element(count, count + 16) - count);
  if (count[sand_] < 32) sand_ = -1;
}

// Many walls carry a narrow strip of bare ground along their upper edge. It is as high as
// the plain right behind it.
void Terrain::FindCrests(std::vector<uint8_t> &known) {
  const int n = w_ * h_, line = w_ * 8;
  crest_.assign(n, 0);
  if (sand_ < 0) return;
  // A few open cells in the middle of rock are part of such a strip.
  std::vector<int> queue;
  std::vector<uint8_t> seen(n), pocket(n);
  auto around = [&](int c, auto &&visit) {
    int x = c % w_, y = c / w_;
    if (x > 0) visit(c - 1);
    if (x < w_ - 1) visit(c + 1);
    if (y > 0) visit(c - w_);
    if (y < h_ - 1) visit(c + w_);
  };
  auto sandy = [&](int i) {
    int c = 0;
    for (int k = 0; k < 64; k++) c += (paint_[((i / w_) * 8 + (k >> 3)) * line + (i % w_) * 8 + (k & 7)] & 15) == sand_;
    return c;
  };
  for (int i = 0; i < n; i++) {
    if (seen[i] || plains_[i] < 0 || kind_[i] != kFlat) continue;
    queue.assign(1, i), seen[i] = 1;
    bool other = false;
    for (size_t q = 0; q < queue.size(); q++)
      around(queue[q], [&](int d) {
        if (plains_[d] < 0) other |= kind_[d] != kFlat && kind_[d] != kCliff;
        else if (!seen[d]) seen[d] = 1, queue.push_back(d);
      });
    if (queue.size() > 6 || other) continue;
    int sand = 0;
    for (int c : queue) sand += sandy(c);
    if (sand >= (int)queue.size() * 24)
      for (int c : queue) pocket[c] = 1;
  }
  auto rock = [&](int i) { return pocket[i] || (!known[i] && plains_[i] < 0 && deck_[i] < 0 && (kind_[i] == kFlat || kind_[i] == kCliff)); };
  // Thin bright lines are only the light on the rock: at least four pixels in both directions.
  std::vector<uint64_t> mask(n, 0);
  for (int i = 0; i < n; i++) {
    int cx = i % w_, cy = i / w_;
    if (cx < 1 || cy < 1 || cx > w_ - 2 || cy > h_ - 2 || !rock(i) || sandy(i) < 6) continue;
    for (int y = -3; y < 8; y++) {
      for (int x = -3; x < 8; x++) {
        int hits = 0;
        for (int k = 0; k < 16; k++) hits += (paint_[(cy * 8 + y + (k >> 2)) * line + cx * 8 + x + (k & 3)] & 15) == sand_;
        if (hits < 15) continue;
        for (int k = 0; k < 16; k++) {
          int px = x + (k & 3), py = y + (k >> 2);
          if (px >= 0 && py >= 0 && px < 8 && py < 8) mask[i] |= 1ull << (py * 8 + px);
        }
      }
    }
  }
  // Its height comes from the highest plain close by, or from the next piece of the strip.
  std::vector<float> height(n, 1e9f);
  queue.clear();
  for (int y = 2; y < h_ - 2; y++) {
    for (int x = 2; x < w_ - 2; x++) {
      int i = I(x, y);
      if (__builtin_popcountll(mask[i]) < 16) continue;
      for (int ring = 1; ring <= 2 && height[i] > 1e8f; ring++) {
        float best = -1e9f;
        for (int dy = -ring; dy <= ring; dy++)
          for (int dx = -ring; dx <= ring; dx++) {
            int c = I(x + dx, y + dy);
            if (plains_[c] >= 0 && !pocket[c] && kind_[c] != kWater) best = std::max(best, cell_h_[c]);
          }
        if (best > -1e8f) height[i] = best;
      }
      if (height[i] < 1e8f) queue.push_back(i);
    }
  }
  for (size_t q = 0; q < queue.size(); q++)
    around(queue[q], [&](int d) { if (height[d] > 1e8f && __builtin_popcountll(mask[d]) >= 16) height[d] = height[queue[q]], queue.push_back(d); });
  // Where a brown edge is drawn between the strip and the plain, the strip is a low wall that
  // nobody can cross. Of a strip that lies right beside the plain every part stays level.
  const float kWall = 8;
  std::vector<float> wall(n, 0.0f);
  for (int i = 0; i < n; i++) {
    if (seen[i] == 2 || height[i] > 1e8f) continue;
    queue.assign(1, i), seen[i] = 2;
    int beside_plain = 0;
    for (size_t q = 0; q < queue.size(); q++) {
      int c = queue[q];
      bool touches = false;
      around(c, [&](int d) {
        touches |= plains_[d] >= 0 && !pocket[d] && kind_[d] != kWater && std::fabs(cell_h_[d] - height[c]) < 1;
        if (height[d] < 1e8f && seen[d] != 2 && std::fabs(height[d] - height[c]) < 1) seen[d] = 2, queue.push_back(d);
      });
      beside_plain += touches;
    }
    if (beside_plain * 2 > (int)queue.size()) continue;
    for (int c : queue) wall[c] = kWall;
  }
  for (int i = 0; i < n; i++) {
    if (height[i] > 1e8f) continue;
    height[i] += wall[i];
    crest_[i] = mask[i], cell_h_[i] = height[i], known[i] = 1;
    if (pocket[i]) plains_[i] = -1;
  }
}

// Lets the height of rock change across the drawn grooves, but hardly along them.
void Terrain::FollowGrooves(const std::vector<int> &cells, const std::function<bool(int, int)> &joined, const std::function<void()> &level_treads) {
  const int n = w_ * h_, line = w_ * 8, high = h_ * 8;
  static const int kX[4] = { 1, 1, 0, -1 }, kY[4] = { 0, 1, 1, 1 };
  std::vector<int> number(n, -1);
  for (size_t k = 0; k < cells.size(); k++) number[cells[k]] = (int)k;
  // Grooves go on in their own direction: there the drawing repeats itself.
  std::vector<std::array<float, 4>> same(cells.size()), along(cells.size());
  for (size_t k = 0; k < cells.size(); k++) {
    int cx = cells[k] % w_ * 8, cy = cells[k] / w_ * 8;
    for (int d = 0; d < 4; d++) {
      int hits = 0, all = 0;
      for (int far = 4; far <= 12; far += 4) {
        for (int sign = -1; sign <= 1; sign += 2) {
          int ox = kX[d] * far * sign, oy = kY[d] * far * sign;
          for (int p = 0; p < 16; p++) {
            int x = cx + (p & 3) * 2 + (p >> 2 & 1), y = cy + (p >> 2) * 2, x2 = x + ox, y2 = y + oy;
            if (x2 < 0 || y2 < 0 || x2 >= line || y2 >= high || number[I(x2 >> 3, y2 >> 3)] < 0) continue;
            hits += paint_[y * line + x] == paint_[y2 * line + x2], all++;
          }
        }
      }
      same[k][d] = all ? (float)hits / all : 0;
    }
  }
  for (size_t k = 0; k < cells.size(); k++) {
    int cx = cells[k] % w_, cy = cells[k] / w_;
    float sum[4] = {};
    for (int y = std::max(cy - 1, 0); y <= std::min(cy + 1, h_ - 1); y++)
      for (int x = std::max(cx - 1, 0); x <= std::min(cx + 1, w_ - 1); x++)
        if (int c = number[I(x, y)]; c >= 0)
          for (int d = 0; d < 4; d++) sum[d] += same[c][d] * (c == (int)k ? 2 : 1);
    // A front never has grooves that run downhill, nor has the rock beside stairs.
    bool stairs = false;
    for (int x = std::max(cx - 2, 0); x <= std::min(cx + 2, w_ - 1); x++) stairs |= kind_[I(x, cy)] == kStairs;
    if (stairs) sum[1] = sum[2] = sum[3] = 0;
    if (kind_[cells[k]] == kCliff && sum[2] < 1.6f * std::max(sum[0], 1.0f)) sum[2] = 0;
    int best = (int)(std::max_element(sum, sum + 4) - sum);
    for (int d = 0; d < 4; d++) along[k][d] = d & 1 ? 0.0f : 0.03f;
    if (sum[best] > sum[(best + 2) & 3] * 1.15f) along[k][best] = 1;
  }
  // A groove goes on where the wall turns by 45 degrees: the drawing leads it around the corner.
  auto goes_on = [&](size_t k, int c, int d) {
    if (along[k][d] == 1 && along[c][d] == 1) return true;
    // Only the straight one is led on, else it would meet two of the slanted ones.
    if ((d & 1) || (along[k][d] < 1 && along[c][d] < 1)) return false;
    const auto &other = along[k][d] == 1 ? along[c] : along[k];
    return other[(d + 1) & 3] == 1 || other[(d + 3) & 3] == 1;
  };
  // The cells along one groove. Long grooves count no more than short ones, else a wall that
  // fans out around a corner would be steep where it is narrow and flat where it is wide.
  std::vector<int> root(cells.size()), size(cells.size(), 0);
  for (size_t k = 0; k < cells.size(); k++) root[k] = (int)k;
  auto find = [&](int k) { while (root[k] != k) k = root[k] = root[root[k]]; return k; };
  for (size_t k = 0; k < cells.size(); k++) {
    int cx = cells[k] % w_, cy = cells[k] / w_;
    for (int d = 0; d < 4; d++) {
      int x = cx + kX[d], y = cy + kY[d];
      if (x < 0 || x >= w_ || y >= h_ || !joined(cells[k], I(x, y))) continue;
      int c = number[I(x, y)];
      if (c >= 0 && goes_on(k, c, d)) root[find((int)k)] = find(c);
    }
  }
  for (size_t k = 0; k < cells.size(); k++) size[find((int)k)]++;
  auto across = [&](size_t k) { return 0.03f * std::min(std::max(8.0f / size[find((int)k)], 0.2f), 2.0f); };
  // A front never rises above the ground at its top or sinks below the one at its foot.
  std::vector<float> least(cells.size(), -1e9f), most(cells.size(), 1e9f);
  for (size_t k = 0; k < cells.size(); k++) {
    if (along[k][0] < 1) continue;
    int up = cells[k], down = cells[k];
    while (up >= w_ && number[up] >= 0 && joined(up, up - w_)) up -= w_;
    while (down < n - w_ && number[down] >= 0 && joined(down, down + w_)) down += w_;
    if (number[up] >= 0 || number[down] >= 0 || cell_h_[up] < cell_h_[down] + 1) continue;
    least[k] = cell_h_[down] - (kind_[down] == kWater ? 5 : 0), most[k] = cell_h_[up];
  }
  struct Edge { int to; float weight, drop; };
  std::vector<Edge> edges;
  std::vector<int> start(1, 0);
  for (size_t k = 0; k < cells.size(); k++) {
    int cx = cells[k] % w_, cy = cells[k] / w_;
    for (int d = 0; d < 4; d++)
      for (int sign = -1; sign <= 1; sign += 2) {
        int x = cx + kX[d] * sign, y = cy + kY[d] * sign;
        if (x < 0 || y < 0 || x >= w_ || y >= h_ || !joined(cells[k], I(x, y))) continue;
        int c = number[I(x, y)];
        // Known ground beside it counts like any neighbour, whatever the grooves do there.
        float weight = c >= 0 && goes_on(k, c, d) ? 1.0f : 0.0f;
        if (!(d & 1) && weight < 1) weight = c >= 0 ? (across(k) + across(c)) / 2 : across(k);
        if (d == 0 && ladder_[I(x, y)] >= 0) weight = 4;  // the same plane
        // The water begins right at the edge of its cell, half as far away as the middle.
        const bool wet = c < 0 && kind_[I(x, y)] == kWater && ladder_[I(x, y)] < 0;
        if (weight > 0) edges.push_back({ I(x, y), wet ? 2 * weight : weight, wet ? 5.0f : 0.0f });
      }
    start.push_back((int)edges.size());
  }
  for (int iter = 0; iter < 200; iter++) {
    for (size_t j = 0; j < cells.size(); j++) {
      size_t k = iter & 1 ? cells.size() - 1 - j : j;
      float s = 0, t = 0;
      for (int e = start[k]; e < start[k + 1]; e++) s += edges[e].weight * (cell_h_[edges[e].to] - edges[e].drop), t += edges[e].weight;
      if (t > 0) cell_h_[cells[k]] += 1.7f * (s / t - cell_h_[cells[k]]);
      cell_h_[cells[k]] = std::min(std::max(cell_h_[cells[k]], least[k]), most[k]);
    }
    level_treads();
  }
}

// The drawn edge between a plain and the rock below it. Marks every pixel of the rock's
// cells that still shows the ground of the plain, and where the edge crosses the grid.
void Terrain::FindLips(const Hd2dScene &s) {
  const int n = w_ * h_, kDeep = 3;  // cells the ground may reach into the rock
  lip_.assign(n, 0);                 // pixels of ground in each cell of rock
  inner_.assign((w_ + 1) * (h_ + 1), 0), top_.assign((w_ + 1) * (h_ + 1), 0.0f);
  cross_[0].assign(inner_.size(), 0.0f), cross_[1].assign(inner_.size(), 0.0f);
  auto colour = [&](int i, int px, int py) { return (int)paint_[((i / w_) * 8 + py) * w_ * 8 + (i % w_) * 8 + px]; };
  auto pyramid = [&](int i) {  // its beams have the colours of the ground
    int x = from_[i] % 512, y = from_[i] / 512;
    return s.dark_world && from_[i] >= 0 && x >= 192 && x < 320 && y >= 192 && y < 320;
  };
  auto moves = [&](int i) { return (unsigned)((s.words[i] & 0x3ff) - kHd2dMovingTile) < kHd2dMovingTiles; };  // water at its foot
  auto may_have = [&](int i) { return plains_[i] < 0 && deck_[i] < 0 && (kind_[i] == kFlat || kind_[i] == kCliff) && !pyramid(i) && !moves(i); };
  std::map<int, std::vector<uint8_t>> masks;
  struct Pixel { int cell, x, y, from, depth, soil; };
  std::vector<Pixel> queue;
  std::vector<float> height(n, 0.0f);
  std::map<int, uint64_t> common;  // two words for the colours 0..127 around a cell of the plain
  auto is_ground = [&](int plain, int c) {
    auto it = common.find(plain * 2);
    if (it == common.end()) {
      int count[128] = {}, all = 0, px = plain % w_, py = plain / w_;
      for (int y = std::max(py - 2, 0); y <= std::min(py + 2, h_ - 1); y++)
        for (int x = std::max(px - 2, 0); x <= std::min(px + 2, w_ - 1); x++)
          if (plains_[I(x, y)] == plains_[plain] && !moves(I(x, y)))
            for (int k = 0; k < 64; k++) count[colour(I(x, y), k & 7, k >> 3)]++, all++;
      uint64_t bits[2] = {};
      for (int k = 0; k < 128; k++)
        if (count[k] * 8 > all) bits[k >> 6] |= 1ull << (k & 63);
      common[plain * 2 + 1] = bits[1];
      it = common.insert({ plain * 2, bits[0] }).first;
    }
    return ((c >> 6 ? common[plain * 2 + 1] : it->second) >> (c & 63) & 1) != 0;
  };
  // The strip of soil along the edge of a wall seen from behind or from the side is part of the plain,
  // too narrow to be a crest. In front of a wall the same colour is light on the rock.
  const int kSoil = 7;  // pixels
  auto soil = [&](int cell, int c) {
    return sand_ >= 0 && (c & 15) == sand_ && cell >= w_ && cell + w_ < n && cell_h_[cell - w_] < cell_h_[cell + w_] + 2;
  };
  auto enter = [&](int cell, int x, int y, int from, int depth, int soiled) {
    if (!may_have(cell) || depth > kDeep) return;
    if (crest_[cell] ? std::fabs(cell_h_[cell] - cell_h_[from]) > 1 : cell_h_[cell] > cell_h_[from] - 0.5f) return;
    std::vector<uint8_t> &m = masks[cell];
    if (m.empty()) m.assign(64, 0);
    if (m[y * 8 + x]) return;
    const int c = colour(cell, x, y);
    if (soil(cell, c)) soiled++;
    else if (!is_ground(from, c)) return;
    if (soiled > kSoil) return;
    m[y * 8 + x] = 1;
    if (!lip_[cell]++) height[cell] = cell_h_[from];
    queue.push_back({ cell, x, y, from, depth, soiled });
  };
  for (int y = 0; y < h_; y++) {
    for (int x = 0; x < w_; x++) {
      int i = I(x, y);
      if (plains_[i] < 0 || kind_[i] == kWater) continue;
      for (int k = 0; k < 8; k++) {
        if (x > 0) enter(i - 1, 7, k, i, 1, 0);
        if (x < w_ - 1) enter(i + 1, 0, k, i, 1, 0);
        if (y > 0) enter(i - w_, k, 7, i, 1, 0);
        if (y < h_ - 1) enter(i + w_, k, 0, i, 1, 0);
      }
    }
  }
  for (size_t q = 0; q < queue.size(); q++) {
    const Pixel p = queue[q];
    for (int k = 0; k < 4; k++) {
      int x = p.x + (k == 0) - (k == 1), y = p.y + (k == 2) - (k == 3), cx = p.cell % w_ + (x > 7) - (x < 0), cy = p.cell / w_ + (y > 7) - (y < 0);
      if (cx < 0 || cy < 0 || cx >= w_ || cy >= h_) continue;
      enter(I(cx, cy), x & 7, y & 7, p.from, p.depth + (I(cx, cy) != p.cell), p.soil);
    }
  }
  auto ground = [&](int cx, int cy, int px, int py) {  // is this pixel level ground?
    if (cx < 0 || cy < 0 || cx >= w_ || cy >= h_) return false;
    int i = I(cx, cy);
    if (plains_[i] >= 0) return true;
    if (crest_[i] && (crest_[i] >> (py * 8 + px) & 1)) return true;
    if (crest_[i] && !masks.count(i)) return false;
    return lip_[i] > 0 && masks[i][py * 8 + px] != 0;
  };
  for (int i = 0; i < n; i++) {
    if (crest_[i]) lip_[i] = std::max(lip_[i], (int)__builtin_popcountll(crest_[i])), height[i] = cell_h_[i];
    else if (lip_[i] >= 16) cell_h_[i] = height[i];
  }
  for (int y = 1; y < h_; y++) {
    for (int x = 1; x < w_; x++) {
      const int cells[4] = { I(x - 1, y - 1), I(x, y - 1), I(x - 1, y), I(x, y) };
      if (!lip_[cells[0]] && !lip_[cells[1]] && !lip_[cells[2]] && !lip_[cells[3]]) continue;
      int around = ground(x - 1, y - 1, 7, 7) + ground(x, y - 1, 0, 7) + ground(x - 1, y, 7, 0) + ground(x, y, 0, 0);
      if (around < 3) continue;
      float sum = 0, count = 0;
      for (int c : cells)
        if (lip_[c]) sum += height[c], count++;
      inner_[V(x, y)] = 1, top_[V(x, y)] = sum / count;
    }
  }
  // Along every line of the grid: how many pixels of ground there are.
  for (int y = 1; y < h_; y++) {
    for (int x = 1; x < w_; x++) {
      // Both cells beside the line have to bend there, else a gap would open.
      const int c = I(x, y), up = c - w_, left = c - 1;
      auto bends = [&](int a, int b) { return plains_[a] < 0 && plains_[b] < 0 && deck_[a] < 0 && deck_[b] < 0 && lip_[a] + lip_[b] > 0; };
      int across = 0, down = 0;
      for (int k = 0; k < 8; k++) {
        across += ground(x, y - 1, k, 7) + ground(x, y, k, 0);
        down += ground(x - 1, y, 7, k) + ground(x, y, 0, k);
      }
      cross_[0][V(x, y)] = bends(up, c) ? std::min(std::max(across / 16.0f, 0.1f), 0.9f) : 1, cross_[1][V(x, y)] = bends(left, c) ? std::min(std::max(down / 16.0f, 0.1f), 0.9f) : 1;
    }
  }
}

float Terrain::DeckHeight(const Deck &d, float x, float y) const {
  float t = d.across ? (x - d.x0) / (d.x1 + 1 - d.x0) : (y - d.y0) / (d.y1 + 1 - d.y0);
  return d.start + (d.end - d.start) * std::min(std::max(t, 0.0f), 1.0f);
}

int Terrain::BelowDeck(int x, int y) const {
  // What is drawn beside the bridge is mirrored at its edges.
  const Deck &d = decks_[deck_[I(x, y)]];
  int first = d.across ? d.y0 : d.x0, last = d.across ? d.y1 : d.x1, size = d.across ? h_ : w_, at = d.across ? y : x;
  int low = 2 * first - 1 - at, high = 2 * last + 1 - at;
  int from = (at - first < last - at && low >= 0) || high >= size ? std::max(low, 0) : high;
  return d.across ? I(x, from) : I(from, y);
}

void Terrain::MeasurePatches() {
  for (int y = 0; y < h_ - 1; y++) {
    for (int x = 0; x < w_; x++) {
      int p = patch_[I(x, y)];
      if (p < 0 || patch_[I(x, y + 1)] == p) continue;
      int foot = std::min(y + 1 + patches_[p].wall_rows, h_);
      patches_[p].ground += 0.5f * (ground_[V(x, foot)] + ground_[V(x + 1, foot)]);
      patches_[p].samples++;
    }
  }
  for (Patch &p : patches_)
    p.ground /= std::max(p.samples, 1);
}

// Tree tops bulge up with the distance to the edge of the leaves.
void Terrain::BuildCanopyDomes() {
  const float inf = 1e6f, diag = 1.41421f;
  const int vw = w_ + 1;
  dome_.assign(vw * (h_ + 1), inf);
  for (int y = 0; y <= h_; y++) {
    for (int x = 0; x <= w_; x++) {
      for (int dy = -1; dy <= 0; dy++)
        for (int dx = -1; dx <= 0; dx++) {
          int cx = x + dx, cy = y + dy;
          if (cx >= 0 && cy >= 0 && cx < w_ && cy < h_ && kind_[I(cx, cy)] != kCanopy)
            dome_[V(x, y)] = 0;
        }
    }
  }
  auto relax = [&](int x, int y, int dx, int dy, float c) {
    if (x + dx >= 0 && x + dx < vw && y + dy >= 0 && y + dy <= h_)
      dome_[V(x, y)] = std::min(dome_[V(x, y)], dome_[V(x + dx, y + dy)] + c);
  };
  for (int y = 0; y <= h_; y++)
    for (int x = 0; x < vw; x++)
      relax(x, y, -1, 0, 1), relax(x, y, 0, -1, 1), relax(x, y, -1, -1, diag), relax(x, y, 1, -1, diag);
  for (int y = h_; y >= 0; y--)
    for (int x = vw - 1; x >= 0; x--)
      relax(x, y, 1, 0, 1), relax(x, y, 0, 1, 1), relax(x, y, 1, 1, diag), relax(x, y, -1, 1, diag);
  for (float &d : dome_)
    d = kDomeHeight * std::sin(1.5708f * std::min(d / kDomeRadius, 1.0f));
}

// One object in one column: `faces` upright rows starting at row `bottom`, then
// everything up to and including row `top` as its upper side.
// Marks column x of the stone whose lowest row is <bottom>. The shape itself is
// built once, at the upper left cell.
bool Terrain::PlaceStone(int x, int bottom, int size, uint8_t shape) {
  uint8_t a = attr_[I(x, bottom)];
  int left = 0, right = 0;
  while (x - left - 1 >= 0 && attr_[I(x - left - 1, bottom)] == a) left++;
  while (x + right + 1 < w_ && attr_[I(x + right + 1, bottom)] == a) right++;
  if ((left + right + 1) % size || bottom - size + 1 < 0) return false;
  int x0 = x - left % size, y0 = bottom - size + 1;
  for (int y = y0; y <= bottom; y++)
    for (int c = x0; c < x0 + size; c++)
      if (attr_[I(c, y)] != a) return false;
  for (int y = y0; y <= bottom; y++)
    raised_[I(x, y)] = 1, stone_[I(x, y)] = x == x0 && y == y0 ? shape : (uint8_t)kStonePart,
    plain_[I(x, y)] = I(x0, y0);  // the corner of the drawing shows what the object stands on
  return true;
}

// A hole in the ground with stairs down to the north. The drawing shows it from
// above and a little from the south, so a pixel at depth d belongs d further north.
void Terrain::EmitStairwell(int x, int y) {
  const float left = 7, right = 25, back = 2, front = 24, depth = 9;  // of the opening, in its drawing
  const float u = x * kCell, v = y * kCell, wx = x0_ + u, wy = y0_ + v;
  const float level = GroundAt(wx + 16, wy + 16);
  auto at = [&](float px, float pz, float h, float tu, float tv, float nx, float ny, float nz) {
    return Vertex{ wx + px, h, wy + pz, u + tu, v + tv, nx, ny, nz, kMatGround, 0, u, v, u + 32, v + 32 };
  };
  // The frame lies flat on the ground. Cut at the cells so that it meets its neighbours.
  auto frame = [&](float x1, float y1, float x2, float y2) {
    auto p = [&](float px, float py) { float g = GroundAt(wx + px, wy + py); return at(px, py + g, g, px, py, 0, 1, 0); };
    for (float a = y1; a < y2;) {
      float b = std::min((std::floor(a / kCell) + 1) * kCell, y2);
      for (float l = x1; l < x2;) {
        float r = std::min((std::floor(l / kCell) + 1) * kCell, x2);
        Quad(p(l, a), p(l, b), p(r, b), p(r, a));
        l = r;
      }
      a = b;
    }
  };
  frame(0, 0, left, 32), frame(right, 0, 32, 32), frame(left, 0, right, back), frame(left, front, right, 32);

  // Stairs from the floor up to the front of the frame, each with the wall below it.
  struct Step { float v1, v2, z1, z2, depth; };
  const Step steps[4] = { { back + depth, 16, back - 5, 8, depth }, { 16, 18, 8, 13, 6 }, { 18, 21, 13, 18.5f, 4 }, { 21, 24, 18.5f, front + 5, 2 } };  // both ends reach under the frame, the ground may slope
  const float low = level - depth;
  for (const Step &t : steps) {
    float h = level - t.depth, z1 = level + t.z1, z2 = level + t.z2;
    Quad(at(left, z1, h, left, t.v1, 0, 1, 0), at(left, z2, h, left, t.v2, 0, 1, 0), at(right, z2, h, right, t.v2, 0, 1, 0), at(right, z1, h, right, t.v1, 0, 1, 0));
    Quad(at(left, z1, h, left, 20, 0, 0, -1), at(left, z1, low, left, 20, 0, 0, -1), at(right, z1, low, right, 20, 0, 0, -1), at(right, z1, h, right, 20, 0, 0, -1));
  }
  // Walls, hanging down from the inner edge of the frame. Same cuts, so no gaps.
  auto wall = [&](float x1, float y1, float x2, float y2, float nx, float nz) {
    auto p = [&](float px, float py, bool top) {
      float g = GroundAt(wx + px, wy + py), h = top ? g : low;
      float tu = nz != 0 ? px : px + (top ? -3 * nx : 0), tv = nz > 0 ? py + (top ? 0 : depth) : std::max(py, back + 6);
      return at(px, py + g, h, tu, tv, nx, 0, nz);
    };
    bool along_x = y1 == y2;
    float a = along_x ? x1 : y1, end = along_x ? x2 : y2;
    while (a < end) {
      float b = std::min((std::floor(a / kCell) + 1) * kCell, end);
      float ax = along_x ? a : x1, ay = along_x ? y1 : a, bx = along_x ? b : x1, by = along_x ? y1 : b;
      Quad(p(ax, ay, true), p(ax, ay, false), p(bx, by, false), p(bx, by, true));
      a = b;
    }
  };
  wall(left, back, right, back, 0, 1), wall(left, front, right, front, 0, -1);
  wall(left, back, left, front, 1, 0), wall(right, back, right, front, -1, 0);
}

void Terrain::EmitStone(int x, int y, int size) {
  float u = x * kCell, v = y * kCell, half = size * kCell / 2;
  float wx = x0_ + u, wy = y0_ + v;
  AppendStone(verts_, size, wx, wy, u, v, kMatObject, std::max(GroundAt(wx + half, wy + half), GroundAt(wx + half, wy + half * 2 - 1)),
              [&](float px, float py) { return GroundAt(px, py); });
}

void AppendStone(std::vector<Vertex> &out, int size, float x, float y, float u, float v, float material, float level,
                 const std::function<float(float, float)> &foot_height) {
  const StoneShape &shape = size == 4 ? kBigStone : kSmallStone;
  float w = size * kCell;
  auto quad = [&](const Vertex &a, const Vertex &b, const Vertex &c, const Vertex &d) { out.insert(out.end(), { a, b, c, a, c, d }); };
  auto corner = [&](const float *c, bool top) {
    // It stands upright on a slope as well: uphill it sinks in, downhill it reaches lower.
    float px = x + c[0], py = y + c[1], g = level;
    for (int k = 0; k < 4 && !top; k++) g = foot_height(px, std::clamp(y + c[1] + level - g, y, y + w));
    return Vertex{ px, top ? level + shape.height : std::clamp(g, level - 8, level), py + level, u + c[0], v + c[1], 0, 1, 0, material, -1, u, v, u + w, v + w };
  };
  Vertex foot[8], top[8];
  for (int i = 0; i < 8; i++) foot[i] = corner(shape.foot[i], false), top[i] = corner(shape.top[i], true);
  quad(top[7], top[0], top[1], top[2]), quad(top[6], top[7], top[2], top[3]), quad(top[5], top[6], top[3], top[4]);
  for (int i = 0; i < 8; i++) {
    int k = (i + 1) & 7;
    // Outwards from the edge, and up by how flat the facet is.
    float ex = foot[k].x - foot[i].x, ez = foot[k].z - foot[i].z, el = std::sqrt(ex * ex + ez * ez);
    float ox = ez / el, oz = -ex / el;
    float run = (foot[i].x - top[i].x) * ox + (foot[i].z - top[i].z) * oz, rise = shape.height;
    float len = std::sqrt(run * run + rise * rise);
    Vertex q[4] = { top[i], foot[i], foot[k], top[k] };
    for (Vertex &p : q) p.nx = ox * rise / len, p.ny = run / len, p.nz = oz * rise / len;
    quad(q[0], q[1], q[2], q[3]);
  }
}

namespace {

// A round object is a stack of rings. Every ring knows where it is in the drawing:
// row v (of its centre) and its size there. The drawing shows some rings completely,
// of the others only the front half, which is then used for the back as well.
// lobe: depth of the gaps between eight leaves or roots, as a part of the radius.
struct Ring { float r, h, v, ru, rv; bool whole; };

void AppendRound(std::vector<Vertex> &out, const Ring *ring, int count, float x, float z, float level, float u, float v, const Vertex &style, float lobe = 0, bool octagon = false) {
  const int kSides = octagon ? 8 : lobe > 0 ? 32 : 16;
  const float kStep = 6.2831853f / kSides, kTurn = octagon ? kStep / 2 : 0;  // one flat side to the front
  for (int i = 0; i + 1 < count; i++) {
    const Ring &a = ring[i], &b = ring[i + 1];
    float dr = b.r - a.r, dh = b.h - a.h, len = std::sqrt(dr * dr + dh * dh);
    if (len < 1e-3f) continue;  // only the drawing changes here
    for (int k = 0; k < kSides; k++) {
      Vertex q[4];
      for (int c = 0; c < 4; c++) {
        const Ring &t = c == 0 || c == 3 ? b : a;
        float angle = (k + (c >= 2)) * kStep + kTurn, sn = std::sin(angle), cs = std::cos(angle);
        float in = 1 - lobe * (1 - std::sqrt(std::fabs(std::cos(angle * 4))));
        q[c] = style;
        q[c].x = x + t.r * in * sn, q[c].y = level + t.h, q[c].z = z + t.r * in * cs;
        q[c].u = u + t.ru * in * sn, q[c].v = v + t.v + t.rv * (t.whole ? cs : std::fabs(cs));
        float facing = octagon ? (k + 0.5f) * kStep + kTurn : angle;
        q[c].nx = dh / len * std::sin(facing), q[c].ny = -dr / len, q[c].nz = dh / len * std::cos(facing);
      }
      out.insert(out.end(), { q[0], q[1], q[2], q[0], q[2], q[3] });
    }
  }
}

const Ring kBigCrown[] = { { 15, 17, 55.5f, 2, 0, true }, { 29, 17.5f, 55.5f, 3, 0, true }, { 29, 17.5f, 27.5f, 31.3f, 27.3f, true }, { 31, 22, 27.3f, 28.5f, 25, true }, { 29.5f, 28, 26.5f, 25, 21.5f, true },
  { 25.5f, 33.5f, 25, 20.5f, 17, true }, { 19, 38.5f, 22.5f, 14.5f, 11.5f, true }, { 10.5f, 41.8f, 20.5f, 7.5f, 6, true }, { 0, 43, 19.5f, 0, 0, true } };

}  // namespace

void AppendCrown(std::vector<Vertex> &out, float x, float z, float level, float u, float v, float high, float material) {
  Ring ring[9];
  const float size = high / 55;
  for (int i = 0; i < 9; i++) ring[i] = kBigCrown[i], ring[i].v *= size, ring[i].rv *= size, ring[i].ru *= 0.98f;
  AppendRound(out, ring, 9, x, z, level, u, v, Vertex{ 0, 0, 0, 0, 0, 0, 0, 0, material, 0, u - 32, v, u + 32, v + high }, 0.05f);
}

void AppendBall(std::vector<Vertex> &out, float x, float y, float z, float radius, float stretch, float pitch, float u, float v, float material) {
  const int kRings = 14, kSides = 28;
  Vertex p[kRings + 1][kSides + 1];
  for (int i = 0; i <= kRings; i++) {
    for (int k = 0; k <= kSides; k++) {
      const float up = i * 3.14159265f / kRings, around = k * 6.2831853f / kSides;
      const float nx = std::sin(up) * std::sin(around), ny = std::cos(up), nz = std::sin(up) * std::cos(around);
      Vertex &q = p[i][k];
      q = Vertex{};
      q.x = x + radius * nx, q.y = y + radius * ny / stretch, q.z = z + radius * nz;
      q.u = u + 16 + nx * 15, q.v = v + 16 - (ny * std::cos(pitch) - nz * std::sin(pitch)) * 15;
      q.nx = nx, q.ny = ny, q.nz = nz;
      q.material = material, q.u0 = u, q.v0 = v, q.u1 = u + 32, q.v1 = v + 32;
    }
  }
  for (int i = 0; i < kRings; i++)
    for (int k = 0; k < kSides; k++)
      out.insert(out.end(), { p[i][k], p[i + 1][k], p[i + 1][k + 1], p[i][k], p[i + 1][k + 1], p[i][k + 1] });
}

void AppendBush(std::vector<Vertex> &out, float x, float z, float level, float u, float v, float material) {
  // The drawing is a rosette: broad leaves with light tips around a bud. Every leaf is a blade of its own
  // that rises from the middle and hangs down at its tip, in two layers over a dark core.
  struct Patch { float x0, y0, x1, y1, half; };  // a leaf in the left half of the drawing, from its root to its tip
  static const Patch kFront = { 8, 8.6f, 8, 14, 2 }, kLow = { 6, 8.6f, 1, 10.4f, 1.6f }, kHigh = { 6, 6.2f, 1, 4.4f, 1.6f }, kBack = { 6.6f, 3.9f, 4.4f, 1, 1.4f }, kSmall = { 4.9f, 12, 3, 14, 1 };
  struct Leaf { float angle; const Patch *patch; bool mirror; };  // degrees from the south, to the west
  static const Leaf kLeaves[] = {
    { 180, &kBack, false }, { 128, &kHigh, false }, { -128, &kHigh, true }, { 77, &kLow, false }, { -77, &kLow, true }, { 26, &kLow, false }, { -26, &kLow, true },
    { 154, &kBack, false }, { -154, &kBack, true }, { 103, &kHigh, false }, { -103, &kHigh, true }, { 51, &kLow, false }, { -51, &kLow, true }, { 0, &kFront, false },
  };
  enum { kLower = 7, kSteps = 5 };
  static const float kWide[kSteps + 1] = { 0.45f, 0.8f, 1, 0.98f, 0.7f, 0.12f };
  static const float kPath[2][kSteps + 1][2] = {  // distance from the middle and height
    { { 2, 3.6f }, { 4, 4.6f }, { 5.8f, 4.5f }, { 7.2f, 3.4f }, { 8.2f, 1.9f }, { 8.9f, 0.9f } },
    { { 0.8f, 6.4f }, { 2.4f, 7.8f }, { 4.1f, 8 }, { 5.6f, 7.1f }, { 6.8f, 5.6f }, { 7.6f, 4.5f } },
  };
  const float dark_u = u + 7.5f, dark_v = v + 2.5f;
  auto vertex = [&](float px, float h, float pz, float tu, float tv, float nx, float ny, float nz) {
    const float len = std::sqrt(nx * nx + ny * ny + nz * nz);
    return Vertex{ x + px * 0.9f, level + h * 0.92f, z + pz * 0.9f, tu, tv, nx / len, ny / len, nz / len, material == kMatGround ? -std::max(h / 8.7f, 0.0f) * std::max(h / 8.7f, 0.0f) : material, 0, u, v, u + 16, v + 16 };
  };
  for (int i = 0; i < (int)(sizeof(kLeaves) / sizeof(kLeaves[0])); i++) {
    const Leaf &l = kLeaves[i];
    const Patch &p = *l.patch;
    const bool upper = i >= kLower;
    const float a = l.angle * 0.0174533f, ox = -std::sin(a), oz = std::cos(a), sx = oz, sz = -ox;  // outwards, and across
    const float half = upper ? 2.5f : 2.9f, dx = p.x1 - p.x0, dy = p.y1 - p.y0, len = std::sqrt(dx * dx + dy * dy);
    for (int rim = 1; rim >= 0; rim--) {  // first the dark edge, a little larger and lower
      Vertex q[kSteps + 1][3];
      for (int k = 0; k <= kSteps; k++) {
        const float *at = kPath[upper][k], *from = kPath[upper][std::max(k - 1, 0)], *to = kPath[upper][std::min(k + 1, (int)kSteps)];
        const float run = to[0] - from[0], rise = to[1] - from[1], t = k / (float)kSteps;
        for (int s = -1; s <= 1; s++) {
          const float w = kWide[k] * half + rim * 0.75f, r = at[0] + (rim && k == kSteps ? 0.8f : 0);
          const float h = at[1] - (s ? 0.9f * kWide[k] : 0) - rim * 0.35f;
          float tx = p.x0 + dx * t - dy / len * s * kWide[k] * p.half, ty = p.y0 + dy * t + dx / len * s * kWide[k] * p.half;
          if (l.mirror) tx = 16 - tx;
          const float bend = s * 0.35f, slope = -rise / std::max(run, 0.1f) * 0.6f;
          q[k][s + 1] = vertex(ox * r + sx * s * w, std::max(h, 0.1f), oz * r + sz * s * w, rim ? dark_u : u + tx, rim ? dark_v : v + ty, ox * slope + sx * bend, 1, oz * slope + sz * bend);
        }
      }
      for (int k = 0; k < kSteps; k++)
        for (int s = 0; s < 2; s++)
          out.insert(out.end(), { q[k][s], q[k + 1][s], q[k + 1][s + 1], q[k][s], q[k + 1][s + 1], q[k][s + 1] });
    }
  }
  static const float kCore[][2] = { { 6, 0 }, { 6.2f, 2.4f }, { 4.6f, 5.2f }, { 2.4f, 6.6f }, { 0, 6.8f } };
  static const float kBud[][2] = { { 2.1f, 6.6f }, { 1.8f, 7.9f }, { 1, 8.5f }, { 0, 8.7f } };
  auto dome = [&](const float (*ring)[2], int n, bool bud) {
    const int kSides = 8;
    auto at = [&](int i, int k) {
      const float a = k * 6.2831853f / kSides, sn = std::sin(a), cs = std::cos(a), r = ring[i][0];
      return vertex(sn * r, ring[i][1], cs * r, bud ? u + 8 + sn * r * 0.5f : dark_u, bud ? v + 6 + cs * r * 0.9f : dark_v, sn * r * 0.2f, 1, cs * r * 0.2f);
    };
    for (int i = 0; i + 1 < n; i++)
      for (int k = 0; k < kSides; k++)
        out.insert(out.end(), { at(i + 1, k), at(i, k), at(i, k + 1), at(i + 1, k), at(i, k + 1), at(i + 1, k + 1) });
  };
  dome(kCore, 5, false), dome(kBud, 4, true);
}

// The drawings of the statues show nothing of their sides. They are cut from the same stone: a light upper edge,
// a sunken panel and a base. Colours are pixels of the drawing; the panel is given from back to front and upwards.
struct StoneSide { const char *name; int light[2], body[2], shade[2], line[2]; int base, z0, z1, h0, h1; };
const StoneSide kStoneSides[] = {
  { "statue", { 15, 12 }, { 18, 27 }, { 3, 25 }, { 0, 26 }, 12, 28, 39, 15, 24 },
  { "eagle", { 14, 15 }, { 27, 13 }, { 28, 15 }, { 26, 17 }, 3, 18, 28, 6, 13 },
  { "dark statue", { 22, 15 }, { 21, 18 }, { 6, 26 }, { 12, 26 }, 6, 26, 41, 9, 19 },
  { "broken statue", { 27, 14 }, { 18, 20 }, { 11, 28 }, { 10, 19 }, 6, 31, 42, 9, 22 },
};

// Every pixel of the drawing is a piece of the surface. Row r at height h lies r + h in front of the
// upper edge, so seen from the original camera the object looks exactly as drawn.
void AppendModel(std::vector<Vertex> &out, const Model &m, const std::vector<uint8_t> &in, float x, float z, float level, float u, float v, float material) {
  const int wide = m.w * 8, rows = m.h * 8;
  const StoneSide *stone = nullptr;
  for (const StoneSide &e : kStoneSides)
    if (!strcmp(e.name, m.name)) stone = &e;
  std::vector<uint8_t> part(wide * rows, 0);
  for (int k = 0; k < wide * rows; k++)
    for (int p = 0; in[k] && !part[k] && p < m.num_parts; p++)
      if (k % wide >= m.parts[p].x0 && k % wide < m.parts[p].x1 && k / wide >= m.parts[p].y0 && k / wide < m.parts[p].y1) part[k] = p + 1;
  for (int n = 1; n <= m.num_parts; n++) {
    const ModelPart &p = m.parts[n - 1];
    std::vector<int> first(wide, -1), last(wide, -1);
    int left = wide, right = 0;
    for (int k = 0; k < wide * rows; k++) {
      if (part[k] != n) continue;
      const int px = k % wide, py = k / wide;
      if (first[px] < 0) first[px] = py;
      last[px] = py + 1, left = std::min(left, px), right = std::max(right, px + 1);
    }
    if (right <= left) continue;
    auto curve = [&](float r) {
      if (r <= p.profile[0][0]) return p.profile[0][1];
      for (int i = 0; i < 5; i++)
        if (r <= p.profile[i + 1][0]) return p.profile[i][1] + (p.profile[i + 1][1] - p.profile[i][1]) * (r - p.profile[i][0]) / std::max(p.profile[i + 1][0] - p.profile[i][0], 0.001f);
      return p.profile[5][1];
    };
    auto high = [&](int own, float px, float py) {  // own: the column of the pixel
      const float a = std::max(-1.0f, std::min(1.0f, (px - (left + right) * 0.5f) / ((right - left) * 0.5f)));
      if (p.kind == kSheet) return (float)last[own] - py;
      if (p.kind == kBall) {
        const float dx = a * p.bulge, r = std::sqrt(std::max(p.bulge * p.bulge - dx * dx, 0.05f));
        const float t = std::max(-1.0f, std::min(1.0f, (py - p.profile[0][0]) / (r * 1.4142f)));
        return p.profile[0][1] + r * std::cos(0.7854f + std::asin(t));
      }
      if (p.kind == kBeam) return curve(py - first[own]) - first[own];
      if (p.kind == kHill) {
        const float b = std::max(-1.0f, std::min(1.0f, (py - (p.y0 + p.y1) * 0.5f) / ((p.y1 - p.y0) * 0.5f)));
        return curve(py) + p.bulge * (1 - a * a) * (1 - b * b);
      }
      const float h = std::max(curve(py + p.bulge * (1 - std::sqrt(1 - a * a))), 0.0f);
      if (p.kind != kRound) return h;
      float top = 0;
      for (const auto &q : p.profile) top = std::max(top, q[1]);
      return std::min({ h, curve(py), top * std::sqrt(1 - a * a * 0.85f) });
    };
    auto limit = [&](Vertex &q, int px, int py) { q.u0 = u + px, q.v0 = v + py, q.u1 = q.u0 + 1, q.v1 = q.v0 + 1; };
    // The beam of a gate already covers who is about to walk under it, as in the drawing: his head slips under it and does not jump. So far in front means that no lawn is painted around it.
    const float lean = p.kind == kBeam ? -19.0f : 0.0f;
    const bool curved = p.kind == kBall || p.kind == kHill || p.kind == kRound || p.bulge > 0;
    for (int py = 0; py < rows; py++) {
      for (int px = 0; px < wide; px++) {
        if (part[py * wide + px] != n) continue;
        Vertex q[4];
        float h[4];
        int run = 1;  // pixels in a row that are one flat piece
        if (!curved && p.kind == kSolid)
          while (px + run < wide && part[py * wide + px + run] == n) run++;
        if (run > 1 && px > 0 && part[py * wide + px - 1] == n) run = 0;
        for (int k = 0; k < 4; k++) {
          const float vx = px + (k > 1), vy = py + (k == 1 || k == 2);
          h[k] = high(px, vx, vy);
          q[k] = Vertex{ x + vx, level + h[k], z + vy + level + h[k], u + vx, v + vy, 0, 1, 0, material, lean, 0, 0, 0, 0 };
          limit(q[k], px, py);
        }
        for (int k = 0; k < 4; k++) {  // which way it faces
          const float vx = curved ? q[k].x - x : px + 0.5f, vy = curved ? q[k].v - v : py + 0.5f, e = curved ? 1.0f : 0.4f;
          const float hl = high(px, vx - e, vy), hr = high(px, vx + e, vy), hu = high(px, vx, vy - e), hd = high(px, vx, vy + e);
          const float dx = p.kind == kSheet ? 0 : (hr - hl) / (2 * e), dy = (hd - hu) / (2 * e);  // surface: (1, dx, dx) and (0, dy, 1 + dy)
          float nx = -dx, ny = 1 + dy, nz = -dy;
          if (ny < 0.02f) ny = 0.02f;
          const float len = std::sqrt(nx * nx + ny * ny + nz * nz);
          q[k].nx = nx / len, q[k].ny = ny / len, q[k].nz = nz / len;
        }
        if (run > 0 && !(run == 1 && !curved && p.kind == kSolid && px > 0 && part[py * wide + px - 1] == n)) {
          Vertex w[4] = { q[0], q[1], q[2], q[3] };
          w[2].x += run - 1, w[2].u += run - 1, w[3].x += run - 1, w[3].u += run - 1;
          for (Vertex &e : w) e.u1 = u + px + run;
          out.insert(out.end(), { w[0], w[1], w[2], w[0], w[2], w[3] });
        }
        if (p.skirt == 0) continue;
        static const int kNext[4][2] = { { -1, 0 }, { 0, 1 }, { 1, 0 }, { 0, -1 } };
        for (int k = 0; k < 4; k++) {  // its sides, straight down along the outline
          const int o = (k + 1) & 3, ox = px + kNext[k][0], oy = py + kNext[k][1];
          if (ox >= 0 && oy >= 0 && ox < wide && oy < rows && part[oy * wide + ox] == n) continue;
          if (h[k] + h[o] < 0.2f) continue;
          if ((k == 1 || k == 3) && oy >= 0 && oy < rows && part[oy * wide + ox] && p.kind == kSolid) {  // another part goes on from here
            const ModelPart &other = m.parts[part[oy * wide + ox] - 1];
            const int at = std::max(oy, py);
            float there = other.profile[5][1];
            for (int i = 4; i >= 0; i--)
              if (at <= other.profile[i + 1][0]) there = i == 0 && at <= other.profile[0][0] ? other.profile[0][1] : other.profile[i][1] + (other.profile[i + 1][1] - other.profile[i][1]) * (at - other.profile[i][0]) / std::max(other.profile[i + 1][0] - other.profile[i][0], 0.001f);
            if (other.kind == kSolid && std::fabs(there - h[k]) < 1.5f) continue;
          }
          int cx = px, cy = py;
          if (k == 0 || k == 2) {  // in the colour next to the outline
            const int c = px - kNext[k][0] * 2;
            if (c >= 0 && c < wide && part[py * wide + c] == n) cx = c;
          }
          Vertex a = q[k], b = q[o];
          for (Vertex *w : { &a, &b }) w->nx = kNext[k][0], w->ny = 0, w->nz = kNext[k][1], w->u = u + cx + 0.5f, w->v = v + cy + 0.5f, limit(*w, cx, cy);
          Vertex c = a, d = b;
          c.y = level + std::max(h[k] - p.skirt, 0.0f), d.y = level + std::max(h[o] - p.skirt, 0.0f);
          if (stone && (k == 1 || k == 3)) {  // where only the dark line is cut out, the front goes on behind it, in the same light
            bool on = false;
            for (int r = py + kNext[k][1]; r >= 0 && r < rows; r += kNext[k][1]) on |= part[r * wide + px] == n;
            if (on && k == 3) continue;
            a.nx = c.nx = q[k].nx, a.nz = c.nz = q[k].nz, b.nx = d.nx = q[o].nx, b.nz = d.nz = q[o].nz;
            if (on) a.z -= 0.1f, b.z -= 0.1f, c.z -= 0.1f, d.z -= 0.1f;
          }
          if (stone && (k == 0 || k == 2)) {
            if (std::fabs(a.z - b.z) < 0.01f) continue;
            const int depth = (int)std::floor((a.z + b.z) * 0.5f - z - level), foot = (int)std::floor(std::min(c.y, d.y) - level), top = (int)std::ceil(std::max(h[k], h[o]));
            auto tone = [&](int up) -> const int * {
              const int below = top - 1 - up;
              if (up < stone->base) return up == 0 || up == stone->base - 1 ? stone->line : up == stone->base - 2 ? stone->body : stone->shade;
              if (below < 2) return below == 0 ? stone->light : stone->body;
              if (depth < stone->z0 || depth >= stone->z1 || up < stone->h0 || up >= stone->h1) return stone->shade;
              if (depth == stone->z0 || up == stone->h1 - 1) return stone->line;
              return depth == stone->z1 - 1 || up == stone->h0 ? stone->light : stone->body;
            };
            for (int from = foot, to; from < top; from = to) {
              const int *t = tone(from);
              for (to = from + 1; to < top && tone(to) == t; to++) {}
              Vertex e[4] = { a, c, d, b };
              for (Vertex &w : e) w.u = u + t[0] + 0.5f, w.v = v + t[1] + 0.5f, limit(w, t[0], t[1]);
              e[1].y = std::min(std::max(c.y, level + from), a.y), e[2].y = std::min(std::max(d.y, level + from), b.y);
              if (to < top) e[0].y = std::min(a.y, level + to), e[3].y = std::min(b.y, level + to);
              out.insert(out.end(), { e[0], e[1], e[2], e[0], e[2], e[3] });
            }
            continue;
          }
          if (m.side[2] && (k == 0 || k == 2)) {  // the pattern of its front goes around the corner
            float tall = 0;
            for (const auto &e : p.profile) tall = std::max(tall, e[1]);
            const int su = m.side[0] + (int)(py + h[k]) % m.side[2];
            for (Vertex *w : { &a, &b, &c, &d }) w->u = u + su + 0.5f, w->v = v + m.side[1] + std::fmod(tall - (w->y - level), 14.0f), w->u0 = u + su, w->u1 = w->u0 + 1, w->v0 = v + m.side[1], w->v1 = w->v0 + 14;
            c.v = a.v + (a.y - c.y), d.v = b.v + (b.y - d.y);
          }
          out.insert(out.end(), { a, c, d, a, d, b });
        }
      }
    }
  }
}

// A round pot. x, z: the corner of its drawing on the ground, down: how much lower the pot is in the drawing.
void AppendPot(std::vector<Vertex> &out, float x, float z, float level, float u, float v, float down, bool neck, float material) {
  // Seen from the camera the drawing lies on it exactly as it was painted, a little higher than the floor shows it.
  const float tall = 1.3f, middle = 9.36f;
  auto ring = [&](float r, float row) { return Ring{ r, (13 - row) * tall - (13 - middle), row, r, r / tall, true }; };
  const Ring mouth = ring(2.4f, 3.4f);
  const Ring kRings[] = { ring(3.2f, 10.2f), ring(4.5f, 9.2f), ring(5.4f, 8), ring(6, 6.5f), ring(5.4f, 5.4f), ring(4.2f, 4.5f), ring(3.8f, 4), ring(3.8f, 3.4f),
    mouth, { 2.2f, mouth.h - 1.2f, 3.4f, 2.2f, 1.7f, true }, { 0, mouth.h - 1.2f, 3.4f, 0, 0, true } };
  const size_t first = out.size();
  const Ring kBall[] = { ring(3.2f, 10.2f), ring(4.7f, 9.2f), ring(5.8f, 8), ring(6.4f, 6.6f), ring(6, 5.4f), ring(4.8f, 4.4f), ring(2.8f, 3.6f), ring(0, 3.4f) };  // skulls and the like
  AppendRound(out, neck ? kRings : kBall, neck ? 11 : 8, x + 8, z + middle, level, u + 8, v + down, Vertex{ 0, 0, 0, 0, 0, 0, 0, 0, material, 0, u, v, u + 16, v + 16 });
  for (size_t k = first; k < out.size(); k++) {  // light and shade are part of the drawing
    Vertex &q = out[k];
    const float nx = q.nx * 0.3f, ny = q.ny * 0.3f + 0.7f, nz = q.nz * 0.3f, len = std::sqrt(nx * nx + ny * ny + nz * nz);
    q.nx = nx / len, q.ny = ny / len, q.nz = nz / len;
  }
}

// The pot of the rooms: a round one in the middle of a flat square plate. Its drawing shows both at once.
void Terrain::EmitRoomPot(float u, float v, float level, bool skull) {
  const float X = x0_ + u, Z = y0_ + v + level, g = level + 1;
  // from the drawing, or all in the colour at tu, tv
  auto piece = [&](float x0, float z0, float x1, float z1, float tu, float tv) {
    auto at = [&](float x, float z) {
      const bool one = tu >= 0;
      return Vertex{ X + x, g, Z + z, u + (one ? tu : x), v + (one ? tv : z), 0, 1, 0, kMatObject, 0, u + std::floor(one ? tu : x0), v + std::floor(one ? tv : z0), u + std::ceil(one ? tu : x1), v + std::ceil(one ? tv : z1) };
    };
    Quad(at(x0, z0), at(x0, z1), at(x1, z1), at(x1, z0));
  };
  piece(0, 0, 4, 3, -1, 0), piece(12, 0, 16, 3, -1, 0), piece(4, 0, 12, 1, -1, 0);
  piece(0, 3, 2, 12, -1, 0), piece(14, 3, 16, 12, -1, 0);
  piece(0, 12, 4, 13, -1, 0), piece(12, 12, 16, 13, -1, 0), piece(0, 13, 16, 16, -1, 0);
  piece(4, 1, 12, 3, 1.5f, 5.5f), piece(2, 3, 14, 12, 1.5f, 5.5f), piece(4, 12, 12, 13, 1.5f, 5.5f);
  auto side = [&](float x0, float z0, float x1, float z1, float nx, float nz) {  // dark, like the line around it
    auto at = [&](float x, float h, float z) { return Vertex{ X + x, h, Z + z, u + 8, v + 15.5f, nx, 0, nz, kMatObject, 0, u, v, u + 16, v + 16 }; };
    Quad(at(x0, g, z0), at(x0, level, z0), at(x1, level, z1), at(x1, g, z1));
  };
  side(0, 16, 16, 16, 0, 1), side(0, 0, 0, 16, -1, 0), side(16, 16, 16, 0, 1, 0);
  if (skull) skull_pots_.push_back({ X, Z, g });  // it is drawn with the figures, from the drawing of the one that is carried
  else AppendPot(verts_, X, Z, g, u, v, 0, true, kMatObject);
}

// A block of steel with spikes on all sides, the drawing shows it from above. x, z: its upper left corner.
void AppendBumper(std::vector<Vertex> &out, float x, float z, float level, float u, float v, const uint32_t *drawing, int stride, float material) {
  const int N = 32;
  auto on = [&](int i, int j) { return i >= 0 && j >= 0 && i < N && j < N && drawing[j * stride + i] != 0; };
  int x0 = N, y0 = N, x1 = 0, y1 = 0, dark = -1, darkest = 1 << 20;
  for (int j = 0; j < N; j++)
    for (int i = 0; i < N; i++) {
      if (!on(i, j)) continue;
      x0 = std::min(x0, i), x1 = std::max(x1, i + 1), y0 = std::min(y0, j), y1 = std::max(y1, j + 1);
      const uint32_t c = drawing[j * stride + i];
      const int sum = (c & 255) + (c >> 8 & 255) + (c >> 16 & 255);
      if (sum < darkest) darkest = sum, dark = j * N + i;
    }
  if (dark < 0) return;
  // A flat dome: the drawing lies on it as seen from above. Around it, where it gets steep, it goes on in a round
  // rim with the colours next to it, and a black edge runs down to the floor.
  const float cx = (x0 + x1) / 2.0f, cy = (y0 + y1) / 2.0f, radius = std::max(x1 - x0, y1 - y0) / 2.0f + 0.6f, high = 11, deep = 2.6f;
  auto dome = [&](float i, float j) { const float r = ((i - cx) * (i - cx) + (j - cy) * (j - cy)) / (radius * radius); return high * std::sqrt(std::max(1 - r, 0.04f)); };
  enum { kOut, kShell, kGap };  // gaps: between the shells one looks into it
  auto far = [&](int i, int j) { return std::sqrt((i + 0.5f - cx) * (i + 0.5f - cx) + (j + 0.5f - cy) * (j + 0.5f - cy)); };
  auto what = [&](int i, int j) { return far(i, j) > radius - 2.2f ? kOut : on(i, j) ? kShell : (i + 0.5f - cx) * (i + 0.5f - cx) + (j + 0.5f - cy) * (j + 0.5f - cy) < (radius - 3) * (radius - 3) ? kGap : kOut; };
  auto quad = [&](const Vertex &a, const Vertex &b, const Vertex &c, const Vertex &d) { out.insert(out.end(), { a, b, c, a, c, d }); };
  for (int j = 0; j < N; j++)
    for (int i = 0; i < N; i++) {
      const int kind = what(i, j), from = kind == kShell ? j * N + i : dark;
      if (kind == kOut) continue;
      const float tu = u + from % N + 0.5f, tv = v + from / N + 0.5f;
      auto top = [&](int a, int b) {
        const float dx = a - cx, dy = b - cy, h = dome(a, b) - (kind == kGap ? deep : 0), bend = high * high / (radius * radius) / std::max(dome(a, b), 3.0f);
        return Vertex{ x + dx, level + h, z + dy, u + (kind == kShell ? a : from % N + 0.5f), v + (kind == kShell ? b : from / N + 0.5f), dx * bend, 1, dy * bend, material, 0, u + from % N, v + from / N, u + from % N + 1, v + from / N + 1 };
      };
      quad(top(i, j), top(i, j + 1), top(i + 1, j + 1), top(i + 1, j));
      for (int k = 0; k < 4 && kind == kShell; k++) {
        const int dx = (k == 0) - (k == 1), dy = (k == 2) - (k == 3), next = what(i + dx, j + dy);
        if (next != kGap) continue;
        const int a0 = i + (dx > 0), b0 = j + (dy > 0), a1 = a0 + (dy != 0), b1 = b0 + (dx != 0);
        auto side = [&](int a, int b, bool low) {
          return Vertex{ x + a - cx, level + dome(a, b) - (low ? deep : 0), z + b - cy, tu, tv, (float)dx, 0.4f, (float)dy, material, 0, u + from % N, v + from / N, u + from % N + 1, v + from / N + 1 };
        };
        quad(side(a0, b0, false), side(a0, b0, true), side(a1, b1, true), side(a1, b1, false));
      }
    }
  const int kAround = 64;
  for (int k = 0; k < kAround; k++) {
    const float a0 = k * 6.2831853f / kAround, a1 = (k + 1) * 6.2831853f / kAround, am = (a0 + a1) / 2;
    int i = (int)(cx + std::cos(am) * (radius - 4)), j = (int)(cy + std::sin(am) * (radius - 4));
    if (!on(i, j)) i = dark % N, j = dark / N;
    auto at = [&](float a, float r, float h, float up, int ti, int tj) {
      const float c = std::cos(a), n = std::sin(a);
      return Vertex{ x + c * r, level + h, z + n * r, u + ti + 0.5f, v + tj + 0.5f, c, up, n, material, 0, u + ti, v + tj, u + ti + 1.0f, v + tj + 1.0f };
    };
    const float r[3] = { radius - 3.6f, radius - 1.8f, radius - 0.6f };
    float h[3];
    for (int m = 0; m < 3; m++) h[m] = high * std::sqrt(1 - r[m] * r[m] / (radius * radius)) + 0.12f;
    const float up[3] = { 1.4f, 1.0f, 0.6f };
    auto light = [&](int a, int b) { const uint32_t c = on(a, b) ? drawing[b * stride + a] : 0; return (int)((c & 255) + (c >> 8 & 255) + (c >> 16 & 255)); };
    for (int m = 0; m < 2; m++) {
      const float from = radius - (m ? 1.9f : 3.0f);  // where it is not the outline already
      const int ni = (int)(cx + std::cos(am) * from), nj = (int)(cy + std::sin(am) * from);
      if (light(ni, nj) > darkest + 60 && light(i, j) > darkest + 60) i = ni, j = nj;
      quad(at(a1, r[m], h[m], up[m], i, j), at(a1, r[m + 1], h[m + 1], up[m + 1], i, j), at(a0, r[m + 1], h[m + 1], up[m + 1], i, j), at(a0, r[m], h[m], up[m], i, j));
    }
    quad(at(a1, r[2], h[2], 0.3f, dark % N, dark / N), at(a1, radius, 0, 0.3f, dark % N, dark / N), at(a0, radius, 0, 0.3f, dark % N, dark / N), at(a0, r[2], h[2], 0.3f, dark % N, dark / N));
  }
}

void AppendSpikes(std::vector<Vertex> &out, float x, float z, float level, float u, float v, float material) {
  auto at = [&](float px, float h, float pz, float tu, float tv, float nx, float ny, float nz) {
    return Vertex{ x + px, level + h, z + pz, u + tu, v + tv, nx, ny, nz, material, 0, u, v, u + 16, v + 16 };
  };
  auto quad = [&](const Vertex &a, const Vertex &b, const Vertex &c, const Vertex &d) { out.insert(out.end(), { a, b, c, a, c, d }); };
  const float low = 5.8f, mid = 5, top = 3, shoulder = 4.2f, high = 6.4f;
  struct Tone { float u, v; };
  const Tone kDark{ 1.5f, 0.5f }, kGrey{ 4.5f, 4.5f }, kLight{ 7.5f, 7.5f }, kWhite{ 1.5f, 1.5f };  // the four colours of the drawing
  auto ring = [&](float r0, float h0, float r1, float h1, Tone t) {
    for (int k = 0; k < 4; k++) {
      const float c = k == 0 ? 1 : k == 2 ? -1 : 0, n = k == 1 ? 1 : k == 3 ? -1 : 0, up = (r0 - r1) / std::max(h1 - h0, 0.1f);
      auto p = [&](float side, float r, float h) { return at(8 + c * side * r + n * r, h, 8 + c * r - n * side * r, t.u, t.v, n, up, c); };
      quad(p(-1, r1, h1), p(-1, r0, h0), p(1, r0, h0), p(1, r1, h1));
    }
  };
  ring(low, 0, low, 1.2f, kDark), ring(low, 1.2f, mid, shoulder, kGrey), ring(mid, shoulder, top, high, kGrey);
  quad(at(8 - top, high, 8 - top, 5, 5, 0, 1, 0), at(8 - top, high, 8 + top, 5, 10, 0, 1, 0), at(8 + top, high, 8 + top, 11, 10, 0, 1, 0), at(8 + top, high, 8 - top, 11, 5, 0, 1, 0));
  // Spikes: from the side outwards and a little up, bright above, dark below.
  auto thorn = [&](float px, float pz, float dx, float dz, float length, float thick, float h) {
    const float sx = -dz, sz = dx, tx = px + dx * length, tz = pz + dz * length, th = h + 1.2f, up = thick * 1.2f;
    auto side = [&](float s, float peak, Tone t) {
      out.insert(out.end(), { at(tx, th, tz, t.u, t.v, sx * s, peak > 0 ? 1 : 0.1f, sz * s), at(px + sx * s * thick, h, pz + sz * s * thick, t.u, t.v, sx * s, peak > 0 ? 1 : 0.1f, sz * s),
                              at(px, h + peak, pz, t.u, t.v, sx * s, peak > 0 ? 1 : 0.1f, sz * s) });
    };
    side(-1, up, kWhite), side(1, up, kLight), side(-1, -up, kDark), side(1, -up, kDark);
  };
  for (int k = 0; k < 4; k++) {
    const float dx = k == 0 ? 1.0f : k == 1 ? -1.0f : 0, dz = k == 2 ? 1.0f : k == 3 ? -1.0f : 0;
    for (int s = -1; s <= 1; s += 2) thorn(8 + dx * 5 + dz * s * 2, 8 + dz * 5 + dx * s * 2, dx, dz, 3, 0.8f, 3);
    const float ex = k & 1 ? 0.7071f : -0.7071f, ez = k & 2 ? 0.7071f : -0.7071f;
    thorn(8 + ex * 7, 8 + ez * 7, ex, ez, 3.8f, 0.9f, 3);
  }
}

// Furniture of the houses. x, z: the upper left corner of its cells; u, v: the same in the drawing.
void Terrain::EmitFurniture(int which, int wide, int rows, float x, float z, float u, float v, float level) {
  Vertex style{};
  style.material = kMatObject, style.u0 = u, style.v0 = v, style.u1 = u + wide, style.v1 = v + rows;
  auto at = [&](float px, float h, float pz, float tu, float tv, float nx, float ny, float nz) {
    Vertex q = style;
    q.x = x + px, q.y = level + h, q.z = z + pz, q.u = u + tu, q.v = v + tv, q.nx = nx, q.ny = ny, q.nz = nz;
    return q;
  };
  // A box: its top shows the rows t0..t1 of the drawing, its front f0..f1, its sides the column of the drawing at that edge.
  auto box = [&](float x0, float x1, float z0, float z1, float low, float high, float u0, float u1, float t0, float t1, float f0, float f1) {
    Quad(at(x0, high, z0, u0, t0, 0, 1, 0), at(x0, high, z1, u0, t1, 0, 1, 0), at(x1, high, z1, u1, t1, 0, 1, 0), at(x1, high, z0, u1, t0, 0, 1, 0));
    Quad(at(x0, high, z1, u0, f0, 0, 0, 1), at(x0, low, z1, u0, f1, 0, 0, 1), at(x1, low, z1, u1, f1, 0, 0, 1), at(x1, high, z1, u1, f0, 0, 0, 1));
    for (int side = -1; side <= 1; side += 2) {
      const float px = side < 0 ? x0 : x1, from = side < 0 ? u0 : u1, to = from - side * std::min(z1 - z0, u1 - u0);
      Quad(at(px, high, z1, from, f0, side, 0, 0), at(px, low, z1, from, f1, side, 0, 0), at(px, low, z0, to, f1, side, 0, 0), at(px, high, z0, to, f0, side, 0, 0));
    }
  };
  if (which == kBarrel) {
    static const Ring kRings[] = { { 6.1f, 0, 22, 5.8f, 0, false }, { 7.1f, 3, 19, 6.6f, 0, false }, { 7.4f, 5.5f, 16.5f, 6.7f, 0, false }, { 7, 8.5f, 13.6f, 6.5f, 0, false }, { 6.3f, 10.5f, 11.6f, 6, 0, false },
      { 6.3f, 10.5f, 6, 6, 5, true }, { 0, 10.5f, 6, 0, 0, true } };
    AppendRound(verts_, kRings, 7, x + 8, z + 15.5f, level, u + 8, v, style);
  } else if (which == kStool) {
    static const Ring kRings[] = { { 6.4f, 0, 14.6f, 6, 0, false }, { 6.4f, 3.5f, 11, 6, 0, false }, { 7.3f, 3.6f, 10.4f, 6.8f, 0, false }, { 7.3f, 5.5f, 9.2f, 6.8f, 0, false }, { 7.3f, 5.5f, 5.3f, 6.8f, 4.6f, true }, { 0, 5.5f, 5.3f, 0, 0, true } };
    AppendRound(verts_, kRings, 6, x + 8, z + 8.7f, level, u + 8, v, style, 0, true);
  } else if (which == kSpikes) {
    AppendSpikes(verts_, x, z, level, u, v, kMatObject);
  } else if (which == kRoomTable) {
    const float high = 8.5f, thick = 2.5f, back = 6.5f, front = rows + 0.5f;
    box(0.5f, wide - 0.5f, back, front, high - thick, high, 0.5f, wide - 0.5f, 0.5f, rows - 6, rows - 6, rows - 3.5f);
    for (float pz : { back + 1.5f, front - 5 })
      for (float px : { 2.0f, wide - 5.5f }) box(px, px + 3.5f, pz, pz + 3.5f, 0, high - thick, px, px + 3.5f, rows - 4, rows - 3.5f, rows - 4, rows - 1);
  } else if (which == kTorch || which == kFireBowl || which == kColdBowl) {
    const bool tall = which == kTorch, lit = which != kColdBowl;
    const float cz = tall ? 23.5f : 8.5f, foot = tall ? 9 : 0;
    if (tall) {  // the stone it stands on: its front is drawn, all sides look alike
      auto stone = [&](float r0, float h0, float v0, float r1, float h1, float v1) {
        for (int k = 0; k < 4; k++) {
          const float c = k == 0 ? 1 : k == 2 ? -1 : 0, n = k == 1 ? 1 : k == 3 ? -1 : 0;  // front, right, back, left
          auto p = [&](float side, float r, float h, float tv) { return at(8 + c * side * r + n * r, h, cz + c * r - n * side * r, 8 + side * 7, tv, n, 0.1f, c); };
          Quad(p(-1, r1, h1, v1), p(-1, r0, h0, v0), p(1, r0, h0, v0), p(1, r1, h1, v1));
        }
      };
      auto lid = [&](float r, float h, float tv) { Quad(at(8 - r, h, cz - r, 1.5f, tv, 0, 1, 0), at(8 - r, h, cz + r, 1.5f, tv, 0, 1, 0), at(8 + r, h, cz + r, 1.5f, tv, 0, 1, 0), at(8 + r, h, cz - r, 1.5f, tv, 0, 1, 0)); };
      stone(7, 0, 31.9f, 7, 1.5f, 30), lid(7, 1.5f, 30.5f), stone(6, 1.5f, 30, 5.4f, 9, 19.5f), lid(5.4f, 9, 18.5f);
    }
    // The bowl, its rim, and the fire in it.
    const float v0 = tall ? 18.5f : 15.5f, v1 = tall ? 12.2f : 11.2f, mid = tall ? 6 : 5.5f, high = tall ? 5 : 5.5f;
    const Ring kBowl[] = { { tall ? 5.2f : 6.2f, foot, v0, 6, 0, false }, { 7.2f, foot + high * 0.55f, (v0 + v1) / 2, 6.8f, 0, false }, { 7.6f, foot + high, v1, 7, 0, false },
      { 7.6f, foot + high, mid, 6.9f, 5.2f, true }, { 6, foot + high, mid, 6.1f, 4.4f, true }, { 5.5f, foot + high - 1.8f, mid, 5.2f, 3.6f, true }, { 0, foot + high - 1.8f, mid, 0, 0, true } };
    AppendRound(verts_, kBowl, 7, x + 8, z + cz, level, u + 8, v, style, 0, true);
    if (!lit && getenv("LAMPS")) printf("cold %.0f %.0f\n", x + 8, z + cz - level);
    if (lit) {
      fires_.push_back({ x + 8, level + foot + high + 5, z + cz, kBurns });
      const size_t first = verts_.size();
      const float low = foot + high - 1.7f, r = tall ? 1 : 0.95f, base = tall ? 9 : 7.4f;
      const Ring kFire[] = { { 3.6f * r, low, base, 1.9f, 0, false }, { 4.4f * r, low + 2, base - 0.8f, 2.6f, 0, false }, { 3.6f * r, low + 4.6f, base - 2.2f, 2.4f, 0, false }, { 1.9f * r, low + 7.6f, base - 3.4f, 0.9f, 0, false }, { 0, low + 11 * r, base - 4.3f, 0, 0, false } };
      AppendRound(verts_, kFire, 5, x + 8, z + cz, level, u + 8, v, style, 0, true);
      for (size_t k = first; k < verts_.size(); k++) verts_[k].material = kMatFlame, verts_[k].v = verts_[k].y - level - low, verts_[k].nx = (verts_[k].y - level - low) * 0.09f, verts_[k].ny = 1, verts_[k].nz = 0;
    }
  } else if (which == kFigure || which == kFigureWithTablet || which == kSkullBowl) {
    // All of them stand on a flat square stone with a bright edge.
    auto plain = [&](float x0, float x1, float z0, float z1, float h, float tu, float tv) { Quad(at(x0, h, z0, tu, tv, 0, 1, 0), at(x0, h, z1, tu, tv, 0, 1, 0), at(x1, h, z1, tu, tv, 0, 1, 0), at(x1, h, z0, tu, tv, 0, 1, 0)); };
    box(0.3f, 31.7f, 3, 31.8f, 0, 2, 0.5f, 31.5f, 31.4f, 31.5f, 30.2f, 31.9f);
    plain(1.3f, 30.7f, 4, 5, 2.05f, 5.5f, 29.5f), plain(1.3f, 30.7f, 29.8f, 30.8f, 2.05f, 5.5f, 29.5f), plain(1.3f, 2.3f, 5, 29.8f, 2.05f, 5.5f, 29.5f), plain(29.7f, 30.7f, 5, 29.8f, 2.05f, 5.5f, 29.5f);
    if (which == kSkullBowl) {
      const Ring kRings[] = { { 9, 2, 28.4f, 7, 0, false }, { 11.8f, 5, 25, 10.5f, 0, false }, { 12.8f, 9.5f, 19.6f, 11.6f, 0, false }, { 12.3f, 10.8f, 10.5f, 9.6f, 9.2f, true }, { 10.3f, 10.8f, 10.5f, 8.3f, 8, true },
        { 10, 10.4f, 10.5f, 6.4f, 6, true }, { 8.6f, 6.5f, 10.5f, 5.6f, 5.3f, true }, { 7, 4, 10.5f, 4.6f, 4.4f, true }, { 0, 4, 11.5f, 0, 0, true } };
      AppendRound(verts_, kRings, 9, x + 16, z + 17, level, u + 16, v, style);
    } else {
      const bool tablet = which == kFigureWithTablet;
      std::vector<uint8_t> on(32 * 32, 0);
      for (int k = 0; k < 32 * 32; k++) {
        const int px = std::min(k % 32, 31 - k % 32), py = k / 32;  // the same on both sides
        on[k] = py >= 1 && py <= 28 && px >= (py < 9 ? 4 : py < 24 ? 1 : 4) && !(tablet && px >= 9 && py >= 17);
      }
      ModelPart part{ kRound, 0, 0, 32, 32, 2.5f, 999, {} };
      static const float kLines[2][6][2] = { { { 1, 19 }, { 6, 20 }, { 14, 14.5f }, { 22, 8 }, { 28, 2.5f }, { 32, 0 } }, { { 1, 17 }, { 6, 17 }, { 12, 12 }, { 17, 8 }, { 24, 4.5f }, { 29, 1.5f } } };
      const auto &kLine = kLines[tablet];
      for (int k = 0; k < 6; k++) part.profile[k][0] = kLine[k][0], part.profile[k][1] = kLine[k][1];
      Model m{ "figure", 4, 4, {}, nullptr, &part, 1, {}, true, false, -1, { 0, 0, 0 } };
      AppendModel(verts_, m, on, x, z - level, level, u, v, kMatObject);
      if (tablet) box(9, 23, 24.5f, 31.2f, 2, 9.5f, 9, 23, 17, 22.8f, 23, 30.9f);
    }
  } else if (which == kPedestal) {  // a tray on a wooden foot
    const float cz = 23.5f;
    box(0.7f, 15.3f, cz - 7.5f, cz + 7.5f, 0, 1, 5, 11, 30.2f, 30.8f, 31.1f, 31.9f);  // without the bright corners of its drawing
    for (int k = 0; k < 4; k++) {
      const float c = k == 0 ? 1 : k == 2 ? -1 : 0, n = k == 1 ? 1 : k == 3 ? -1 : 0;
      auto p = [&](float side, float r, float h, float tv) { return at(8 + c * side * r + n * r, h, cz + c * r - n * side * r, 8 + side * 5, tv, n, -0.1f, c); };
      Quad(p(-1, 6.5f, 11, 17.5f), p(-1, 4.6f, 1, 28.5f), p(1, 4.6f, 1, 28.5f), p(1, 6.5f, 11, 17.5f));
    }
    box(0.7f, 15.3f, cz - 7.3f, cz + 7.3f, 11, 14, 1, 15, 1, 12, 12, 15.9f);
  } else if (which == kChest || which == kOpenChest) {
    const bool open = which == kOpenChest;
    const float back = 4.5f, front = 15.5f, body = open ? 6 : 5.5f, line = open ? 10 : 10;  // line: where the front begins in the drawing
    const float mz = (back + front) / 2, r = (front - back) / 2, l = 0.5f, w = 15.5f;
    auto face = [&](float x0, float x1, float zz, float low, float high, float t0, float t1, float n) {
      Quad(at(x0, high, zz, x0, t0, 0, 0, n), at(x0, low, zz, x0, t1, 0, 0, n), at(x1, low, zz, x1, t1, 0, 0, n), at(x1, high, zz, x1, t0, 0, 0, n));
    };
    face(l, w, front, 0, body, line, 15.9f, 1), face(l, w, back, 0, body, line, 15.9f, -1);
    for (int side = -1; side <= 1; side += 2) {
      const float px = side < 0 ? l : w, a = side < 0 ? 0.5f : 15.5f, b = a - side * 5.5f;  // from a golden edge to the middle and back
      for (int k = 0; k < 2; k++) {
        const float z0 = k ? mz : front, z1 = k ? back : mz, u0 = k ? b : a, u1 = k ? a : b;
        Quad(at(px, body, z0, u0, line + 0.9f, side, 0, 0), at(px, 0, z0, u0, 15.9f, side, 0, 0), at(px, 0, z1, u1, 15.9f, side, 0, 0), at(px, body, z1, u1, line + 0.9f, side, 0, 0));
      }
    }
    if (!open) {
      const int kSteps = 8;
      auto arc = [&](int k, float *pz, float *h, float *t) { const float a = kPi * k / kSteps; *pz = mz + r * std::cos(a), *h = body + 5 * std::sin(a), *t = line * (1 - (float)k / kSteps); };
      for (int k = 0; k < kSteps; k++) {
        float z0, h0, t0, z1, h1, t1;
        arc(k, &z0, &h0, &t0), arc(k + 1, &z1, &h1, &t1);
        const float ny = z0 - z1, nz = h1 - h0, len = std::sqrt(ny * ny + nz * nz);
        Quad(at(l, h1, z1, l, t1, 0, ny / len, nz / len), at(l, h0, z0, l, t0, 0, ny / len, nz / len), at(w, h0, z0, w, t0, 0, ny / len, nz / len), at(w, h1, z1, w, t1, 0, ny / len, nz / len));
        for (int side = -1; side <= 1; side += 2) {  // its ends: a golden edge around red wood
          const float px = side < 0 ? l : w, in = 0.72f;
          auto p = [&](float zz, float h, float s, float tu, float tv) { return at(px, body + (h - body) * s, mz + (zz - mz) * s, tu, tv, side, 0, 0); };
          Quad(p(z1, h1, 1, 1.5f, 9.5f), p(z0, h0, 1, 1.5f, 9.5f), p(z0, h0, in, 1.5f, 9.5f), p(z1, h1, in, 1.5f, 9.5f));
          Quad(p(z1, h1, in, 3.5f, 8.5f), p(z0, h0, in, 3.5f, 8.5f), p(z0, h0, 0, 3.5f, 8.5f), p(z1, h1, 0, 3.5f, 8.5f));
        }
      }
    } else {
      // A white rim around the dark inside, and the lid that stands open behind it.
      auto flat = [&](float x0, float x1, float z0, float z1, float h, float tu, float tv) { Quad(at(x0, h, z0, tu, tv, 0, 1, 0), at(x0, h, z1, tu, tv, 0, 1, 0), at(x1, h, z1, tu, tv, 0, 1, 0), at(x1, h, z0, tu, tv, 0, 1, 0)); };
      flat(l, w, front - 1.2f, front, body, 8, 10.5f), flat(l, w, back, back + 1, body, 8, 10.5f), flat(l, l + 1.2f, back, front, body, 1.5f, 5.5f), flat(w - 1.2f, w, back, front, body, 1.5f, 5.5f);
      const float a = l + 1.2f, b = w - 1.2f, c = back + 1, d = front - 1.2f;
      Quad(at(a, 2, c, 3, 6.1f, 0, 1, 0), at(a, 2, d, 3, 9.9f, 0, 1, 0), at(b, 2, d, 13, 9.9f, 0, 1, 0), at(b, 2, c, 13, 6.1f, 0, 1, 0));
      auto wall = [&](float x0, float z0, float x1, float z1, float nx, float nz) { Quad(at(x0, body, z0, 7.5f, 4.5f, nx, 0, nz), at(x0, 2, z0, 7.5f, 4.5f, nx, 0, nz), at(x1, 2, z1, 7.5f, 4.5f, nx, 0, nz), at(x1, body, z1, 7.5f, 4.5f, nx, 0, nz)); };
      wall(a, c, b, c, 0, 1), wall(a, c, a, d, 1, 0), wall(b, c, b, d, -1, 0), wall(a, d, b, d, 0, -1);
      // The closed lid's shape, swung back on its hinges: red wood inside a golden frame.
      const float swing = kPi * 0.58f, cs = std::cos(swing), sn = std::sin(swing);
      auto swung = [&](float px, float ahead, float up, float tu, float tv, float nx, float ny, float nz) {  // ahead, up: from the hinge, closed
        return at(px, body + ahead * sn + up * cs, back + ahead * cs - up * sn, tu, tv, nx, nz * sn + ny * cs, nz * cs - ny * sn);
      };
      const float deep = front - back, edge = 1.4f;
      const float gu = 1.5f, gv = 11.5f, ru = 3.5f, rv = 12.5f;  // a golden and a red pixel of the drawing
      auto panel = [&](float x0, float x1, float a0, float a1, float up, float tu, float tv) {  // on the inside of the lid
        Quad(swung(x0, a1, up, tu, tv, 0, -1, 0), swung(x0, a0, up, tu, tv, 0, -1, 0), swung(x1, a0, up, tu, tv, 0, -1, 0), swung(x1, a1, up, tu, tv, 0, -1, 0));
      };
      panel(l, w, 0, edge, 0, gu, gv), panel(l, w, deep - edge, deep, 0, gu, gv);
      panel(l, l + edge, edge, deep - edge, 0, gu, gv), panel(w - edge, w, edge, deep - edge, 0, gu, gv);
      panel(l + edge, w - edge, edge, deep - edge, 0, ru, rv);
      panel(7, 9, deep - edge - 1.5f, deep - edge, -0.05f, gu, gv);  // the catch of the lock
      const int kSteps = 8;
      auto arc = [&](int k, float *ahead, float *up) { const float a = kPi * k / kSteps; *ahead = r + r * std::cos(a), *up = 4 * std::sin(a); };
      for (int k = 0; k < kSteps; k++) {  // its outer side, seen from behind
        float a0, h0, a1, h1;
        arc(k, &a0, &h0), arc(k + 1, &a1, &h1);
        const float len = std::hypot(a0 - a1, h1 - h0), ny = (a0 - a1) / len, nz = (h1 - h0) / len;
        const bool gold = k == 0 || k == kSteps - 1 || k == 3 || k == 4;
        Quad(swung(l, a1, h1, gold ? gu : ru, gold ? gv : rv, 0, ny, nz), swung(l, a0, h0, gold ? gu : ru, gold ? gv : rv, 0, ny, nz),
             swung(w, a0, h0, gold ? gu : ru, gold ? gv : rv, 0, ny, nz), swung(w, a1, h1, gold ? gu : ru, gold ? gv : rv, 0, ny, nz));
        for (int side = -1; side <= 1; side += 2) {  // its ends
          const float px = side < 0 ? l : w;
          Quad(swung(px, a1, h1, gu, gv, side, 0, 0), swung(px, a0, h0, gu, gv, side, 0, 0), swung(px, r, 0, gu, gv, side, 0, 0), swung(px, r, 0, gu, gv, side, 0, 0));
        }
      }
    }
  } else if (which == kBasin) {  // a wooden tub, the water lies level a little below its rim
    const float high = 7, back = 7.5f, front = rows - 0.5f, l = 0.5f, w = wide - 0.5f, a = 4.5f, b = wide - 4.5f, c = back + 3.5f, d = front - 2.5f, deep = 1.8f;
    auto face = [&](float x0, float z0, float u0, float x1, float z1, float u1, float nx, float nz) { Quad(at(x0, high, z0, u0, rows - 6.5f, nx, 0, nz), at(x0, 0, z0, u0, rows - 0.1f, nx, 0, nz), at(x1, 0, z1, u1, rows - 0.1f, nx, 0, nz), at(x1, high, z1, u1, rows - 6.5f, nx, 0, nz)); };
    face(l, front, l, w, front, w, 0, 1), face(l, back, l, w, back, w, 0, -1), face(l, back, l, l, front, w, -1, 0), face(w, front, l, w, back, w, 1, 0);
    auto rim = [&](float x0, float z0, float x1, float z1, float u0, float t0, float u1, float t1) { Quad(at(x0, high, z0, u0, t0, 0, 1, 0), at(x0, high, z1, u0, t1, 0, 1, 0), at(x1, high, z1, u1, t1, 0, 1, 0), at(x1, high, z0, u1, t0, 0, 1, 0)); };
    rim(l, back, w, c, l, 0.5f, w, 3.4f), rim(l, d, w, front, l, rows - 7.5f, w, rows - 5), rim(l, c, a, d, l, 4, a, rows - 8), rim(b, c, w, d, b, 4, w, rows - 8);
    auto wall = [&](float x0, float z0, float x1, float z1, float nx, float nz) { Quad(at(x0, high, z0, 4.5f, 10, nx, 0, nz), at(x0, high - deep, z0, 4.5f, 10, nx, 0, nz), at(x1, high - deep, z1, 4.5f, 10, nx, 0, nz), at(x1, high, z1, 4.5f, 10, nx, 0, nz)); };
    wall(a, c, b, c, 0, 1), wall(a, c, a, d, 1, 0), wall(b, c, b, d, -1, 0), wall(a, d, b, d, 0, -1);
    style.material = kMatWater;
    Quad(at(a, high - deep, c, 5, 4, 0, 1, 0), at(a, high - deep, d, 5, rows - 8.1f, 0, 1, 0), at(b, high - deep, d, wide - 5, rows - 8.1f, 0, 1, 0), at(b, high - deep, c, wide - 5, 4, 0, 1, 0));
  } else if (which == kKnight) {
    // A knight of stone on two steps. He stands upright, every pixel of the drawing as deep as that part of him is.
    const float cz = 15;
    box(0.5f, 15.5f, 8, 23.5f, 0, 3, 0.5f, 15.5f, 21.2f, 21.8f, 21.2f, 23.9f);
    box(1.5f, 14.5f, 10, 21, 3, 5.5f, 1.5f, 14.5f, 21.2f, 21.8f, 21, 23);
    const int kRows = 21;
    const float foot = 5.5f;
    float fore[kRows][16], aft[kRows][16];  // where his front and his back are; alike: nothing there
    // For each row: how far his outline reaches from the middle, and how deep he is there.
    static const float kShape[kRows][2] = { { 7, 1 }, { 7, 1.5f }, { 7, 3.5f }, { 6, 4.5f }, { 5, 4.5f }, { 5, 4 }, { 5.5f, 3 }, { 6.5f, 3.5f },
      { 7, 5.5f }, { 7, 6 }, { 8, 5.5f }, { 7, 4.5f }, { 7, 4 }, { 7, 4 }, { 7, 4 }, { 7, 4.5f }, { 6.5f, 5 }, { 6, 5 }, { 6, 4 }, { 6, 3.5f }, { 6.5f, 4 } };
    for (int r = 0; r < kRows; r++)
      for (int c = 0; c < 16; c++) {
        const float off = c + 0.5f - 8, wide = kShape[r][0], deep = kShape[r][1];
        fore[r][c] = aft[r][c] = cz;
        if (std::fabs(off) > wide) continue;
        float front = deep * std::sqrt(std::max(1 - off * off / ((wide + 0.6f) * (wide + 0.6f)), 0.0f)), back = front;
        if (r < 7) {  // the head between two wings that stand out to the sides
          if (std::fabs(off) < 3) front = back = deep * std::sqrt(1 - off * off / 14);
          else if (r == 0 && std::fabs(off) < 4) continue;
          else front = 0, back = 1.5f;
        }
        if (r >= 18 && std::fabs(off) < 1) front = 0.5f;  // between his legs
        const float dx = (c + 0.5f - 5) / 4.2f, dy = (r + 0.5f - 14.5f) / 5.0f;
        if (dx * dx + dy * dy < 1) front = 7.5f - 1.5f * (dx * dx + dy * dy);  // the shield he holds before him
        front = std::round(front * 2) / 2, back = std::round(back * 2) / 2;
        fore[r][c] = cz + front, aft[r][c] = cz - back;
      }
    auto there = [&](int c, int r) { return c >= 0 && c < 16 && r >= 0 && r < kRows && fore[r][c] > aft[r][c]; };
    for (int r = 0; r < kRows; r++)
      for (int c = 0; c < 16; c++) {
        if (!there(c, r)) continue;
        const float high = foot + kRows - r, low = high - 1, f = fore[r][c], b = aft[r][c];
        const float tu = c + 0.5f, tv = r + 0.5f;
        auto dot = [&](float px, float h, float pz, float nx, float ny, float nz) { return at(px, h, pz, tu, tv, nx, ny, nz); };
        Quad(at(c, high, f, c, r, 0, 0, 1), at(c, low, f, c, r + 1, 0, 0, 1), at(c + 1, low, f, c + 1, r + 1, 0, 0, 1), at(c + 1, high, f, c + 1, r, 0, 0, 1));
        Quad(dot(c + 1, high, b, 0, 0, -1), dot(c + 1, low, b, 0, 0, -1), dot(c, low, b, 0, 0, -1), dot(c, high, b, 0, 0, -1));
        // Its sides, as far as they stick out past the pixel next to it.
        auto rest = [&](int nc, int nr, auto quad) {
          if (!there(nc, nr)) { quad(b, f); return; }
          if (f > fore[nr][nc]) quad(std::max(fore[nr][nc], b), f);
          if (b < aft[nr][nc]) quad(b, std::min(aft[nr][nc], f));
        };
        for (int side = -1; side <= 1; side += 2) {
          const float px = side < 0 ? c : c + 1;
          rest(c + side, r, [&](float z0, float z1) { Quad(dot(px, high, z0, side, 0, 0), dot(px, low, z0, side, 0, 0), dot(px, low, z1, side, 0, 0), dot(px, high, z1, side, 0, 0)); });
        }
        rest(c, r - 1, [&](float z0, float z1) { Quad(dot(c, high, z0, 0, 1, 0), dot(c, high, z1, 0, 1, 0), dot(c + 1, high, z1, 0, 1, 0), dot(c + 1, high, z0, 0, 1, 0)); });
        if (r + 1 < kRows) rest(c, r + 1, [&](float z0, float z1) { Quad(dot(c, low, z1, 0, -1, 0), dot(c, low, z0, 0, -1, 0), dot(c + 1, low, z0, 0, -1, 0), dot(c + 1, low, z1, 0, -1, 0)); });
      }
  } else if (which == kBottle) {
    static const Ring kRings[] = { { 2.4f, 0, 10.5f, 2.9f, 0, false }, { 2.6f, 1, 9.6f, 2.9f, 0, false }, { 2.6f, 4.4f, 6.4f, 2.9f, 0, false }, { 1.3f, 6.2f, 4.6f, 1.9f, 0, false }, { 1.3f, 7.4f, 3.6f, 1.9f, 0, false }, { 1.5f, 7.5f, 3, 1.9f, 0, false }, { 1.5f, 9.6f, 1.2f, 1.9f, 0, false }, { 0, 9.6f, 1.2f, 0, 0, false } };
    AppendRound(verts_, kRings, 8, x + 4, z + 9, level, u + 4, v, style);
  } else if (which == kShelf) {  // from both sides one sees books
    box(0.5f, wide - 0.5f, rows - 16.5f, rows - 0.5f, 0, 23, 0.5f, wide - 0.5f, 0.5f, 16, 16, rows - 1);
  } else if (which == kBed) {
    const float head = 4, foot = rows - 3.5f, end = rows - 1;  // where the mattress begins and ends
    box(0.5f, wide - 0.5f, head - 2, head, 0, 9.5f, 0.5f, wide - 0.5f, 0.5f, 1.5f, 1, 4.5f);
    box(0.5f, wide - 0.5f, foot, end, 0, 6.5f, 0.5f, wide - 0.5f, rows - 7.5f, rows - 6, rows - 6, rows - 1);
    // The blanket hangs down a little at both sides.
    const int kSteps = 8;
    auto over = [&](int k, float *px, float *h) { const float a = kPi * k / kSteps; *px = wide / 2 - (wide / 2 - 1.2f) * std::cos(a), *h = 3.6f + 2.6f * std::sqrt(std::sin(a) + 1e-4f); };
    for (int k = 0; k < kSteps; k++) {
      float a, b, ha, hb;
      over(k, &a, &ha), over(k + 1, &b, &hb);
      const float nx = ha - hb, ny = b - a, len = std::sqrt(nx * nx + ny * ny), tu = 2.5f + a / wide * (wide - 5), tw = 2.5f + b / wide * (wide - 5);
      Quad(at(a, ha, head, tu, 4, nx / len, ny / len, 0), at(a, ha, foot, tu, rows - 7.5f, nx / len, ny / len, 0), at(b, hb, foot, tw, rows - 7.5f, nx / len, ny / len, 0), at(b, hb, head, tw, 4, nx / len, ny / len, 0));
    }
    for (int side = -1; side <= 1; side += 2) {
      const float px = side < 0 ? 1.2f : wide - 1.2f, tu = side < 0 ? 2.5f : wide - 2.5f;
      Quad(at(px, 3.7f, head, tu, 5, side, 0, 0), at(px, 0, head, tu, 5, side, 0, 0), at(px, 0, foot, tu, rows - 8, side, 0, 0), at(px, 3.7f, foot, tu, rows - 8, side, 0, 0));
    }
  }
}

// How high a box is, from the rows of its drawing.
float Terrain::ThingHeight(int rows) { return rows <= 16 ? 8 : rows <= 24 ? 11 : 13; }

// A thing in a room: round pots, everything else is a box with its drawing on top and in front.
void Terrain::EmitThing(bool rail, const std::vector<uint8_t> &on, int wide, int rows, uint8_t attr, float u, float v, float level, float high) {
  ModelPart part{ kSolid, 0, 0, wide, rows, 0, 999, {} };
  const bool pot = attr >= 0x70 && attr < 0x80;
  // What is only one cell deep keeps a top of three rows. Without it front and back lie in the same plane and flicker.
  const float tall = std::min(high > 0 ? high : rail ? 5 : pot ? 9 : ThingHeight(rows), rows - 3.0f);
  if (pot) part.bulge = 2;
  for (int k = 0; k < 6; k++) part.profile[k][0] = rows, part.profile[k][1] = 0;
  part.profile[0][0] = 0, part.profile[0][1] = tall;
  part.profile[1][0] = rows - tall, part.profile[1][1] = tall;
  Model m{ "thing", wide / 8, rows / 8, {}, nullptr, &part, 1, {}, true, false, -1, { 0, 0, 0 } };
  const size_t first = verts_.size();
  AppendModel(verts_, m, on, x0_ + u, y0_ + v, level, u, v, kMatObject);
  // The front of a rail shows its lower half, not only the dark line at its foot.
  for (size_t k = first; rail && k + 6 <= verts_.size(); k += 6) {
    Vertex *q = &verts_[k];  // upper left, lower left, lower right, upper left, lower right, upper right
    if (q[0].nz != 1 || q[0].ny != 0 || q[0].y - q[1].y < tall - 0.5f) continue;
    const int px = (int)(q[0].u - u), py = (int)(q[0].v - v), top = py + 1 - (int)tall;
    bool whole = top >= 0;
    for (int y = top; y <= py && whole; y++) whole = on[y * wide + px];
    if (!whole) continue;
    for (int c = 0; c < 6; c++) q[c].v0 = v + top, q[c].v1 = v + py + 1, q[c].v = c == 1 || c == 2 || c == 4 ? q[c].v1 : q[c].v0;
  }
}

// Looks for objects whose drawing we know, so that they get a proper shape.
void Terrain::FindProps(const Hd2dScene &s) {
  props_.clear(), plain_.assign(w_ * h_, -1), yard_ = -1;
  auto tile = [&](int x, int y) { return x >= 0 && y >= 0 && x < w_ && y < h_ ? s.words[I(x, y)] & 0x83ff : -1; };
  auto block = [&](int x, int y, int number) {
    const uint16_t *b = s.blocks + number * 4;
    return x >= 0 && y >= 0 && x + 1 < w_ && y + 1 < h_ && s.words[I(x, y)] == b[0] && s.words[I(x + 1, y)] == b[1] && s.words[I(x, y + 1)] == b[2] && s.words[I(x + 1, y + 1)] == b[3];
  };
  auto claim = [&](int x, int y, int w, int h, uint8_t shape) {  // the shape belongs to cell x, y
    for (int cy = y; cy < y + h; cy++)
      for (int cx = x; cx < x + w; cx++)
        if (cx >= 0 && cy >= 0 && cx < w_ && cy < h_)
          attr_[I(cx, cy)] = kHd2dAttr_Prop, props_.push_back({ I(cx, cy), cx == x && cy == y ? shape : (uint8_t)kStonePart });
  };
  FindTowers(s);
  models_.clear();
  static std::vector<int> places;
  static std::vector<std::vector<int>> starts;  // models for each number of the first tile
  if (starts.empty()) {
    starts.resize(1024);
    for (int k = 0; k < (int)(sizeof(kModels) / sizeof(kModels[0])); k++) (kModels[k].place < 0 ? starts[kModels[k].tiles[0] & 0x3ff] : places).push_back(k);
  }
  std::vector<int> uses(1024, 0);
  for (int i = 0; i < w_ * h_; i++) uses[s.words[i] & 0x3ff]++;
  auto model = [&](int x, int y) {
    const int i = I(x, y);
    if (from_[i] < 0 || attr_[i] == kHd2dAttr_Prop) return;
    for (int k : places) {  // a building: only the cells it covers
      const Model &m = kModels[k];
      if (m.place != (s.dark_world ? 512 * 512 : 0) + from_[i]) continue;
      // Keep the terrain tiles when only part of a position-matched model is present.
      if (!FitsModel(x, y, m.w, m.h)) continue;
      for (int c = 0; c < m.w * m.h; c++) {
        const int cx = c % m.w * 8, cy = c / m.w * 8;
        bool covered = c == 0;
        for (int p = 0; p < m.num_parts; p++) covered |= m.parts[p].x0 < cx + 8 && m.parts[p].x1 > cx && m.parts[p].y0 < cy + 8 && m.parts[p].y1 > cy;
        if (covered) claim(x + c % m.w, y + c / m.w, 1, 1, c == 0 ? kModel : kStonePart);
      }
      models_[i] = k;
      for (int c = 0; c < m.w * m.h; c++) {
        const int cell = I(x + c % m.w, y + c / m.w);
        if (attr_[cell] != kHd2dAttr_Prop) continue;
        for (int d = cell; d < w_ * h_; d += w_)
          if (attr_[d] == 0) { plain_[cell] = d; break; }
      }
      return;
    }
    for (int k : starts[s.words[i] & 0x3ff]) {
      const Model &m = kModels[k];
      const int area = (s.dark_world ? 64 : 0) + from_[i] / 512 / 64 * 8 + from_[i] % 512 / 64;
      bool same = (m.areas[area >> 5] >> (area & 31) & 1) && FitsModel(x, y, m.w, m.h);
      for (int c = 0; same && c < m.w * m.h; c++) same = (s.words[I(x + c % m.w, y + c / m.w)] & 0xc3ff) == m.tiles[c];
      if (!same) continue;
      claim(x, y, m.w, m.h, kModel);
      models_[i] = k;
      // Below it goes on what is beside it.
      int plain = m.bare ? i : -1;
      auto look = [&](int cx, int cy) {
        if (m.bare || cx < 0 || cy < 0 || cx >= w_ || cy >= h_ || attr_[I(cx, cy)] != 0) return;
        if (plain < 0 || uses[s.words[I(cx, cy)] & 0x3ff] > uses[s.words[plain] & 0x3ff]) plain = I(cx, cy);
      };
      for (int c = -1; c <= m.w; c++) look(x + c, y + m.h), look(x + c, y - 1);
      for (int c = 0; c < m.h; c++) look(x - 1, y + c), look(x + m.w, y + c);
      for (int c = 0; plain >= 0 && c < m.w * m.h; c++) plain_[I(x + c % m.w, y + c / m.w)] = plain;
      return;
    }
  };
  root_ground_ = -1;
  int pool = -1;
  for (int i = 0; i < w_ * h_ && pool < 0 && s.dark_world; i++)
    if (from_[i] >= 384 * 512 && from_[i] % 512 < 128 && (s.words[i] & 0x3ff) == 0x1b4) pool = i;
  for (int y = 0; y < h_; y++) {
    for (int x = 0; x < w_; x++) {
      if (pool >= 0 && from_[I(x, y)] >= 384 * 512 && from_[I(x, y)] % 512 < 128 && (s.words[I(x, y)] >> 10 & 7) == 6 && attr_[I(x, y)] != kHd2dAttr_Prop) {  // roots and sprouts in the swamp
        const int r = s.words[I(x, y)] & 0x3ff;
        if ((r >= 0x103 && r <= 0x106) || (r >= 0x113 && r <= 0x115)) claim(x, y, 1, 1, kRoot), plain_[I(x, y)] = pool;
        if (r == 0x106) root_ground_ = (y * 8 + (s.words[I(x, y)] & 0x8000 ? 7 : 0)) * w_ * 8 + x * 8 + (s.words[I(x, y)] & 0x4000 ? 0 : 7);  // the thin end of a root: water in its corner
      }
      if (attr_[I(x, y)] != kHd2dAttr_Prop && !((x | y) & 1) && block(x, y, 0x38c) && block(x + 2, y, 0x38d) && block(x, y + 2, 0x38e) && block(x + 2, y + 2, 0x38f)) {  // a gravestone
        claim(x, y, 4, 4, kGrave);
        int bare = I(x, y);  // below it the lawn goes on
        for (int cy = y + 4; cy < std::min(y + 8, h_); cy++)
          if (attr_[I(x, cy)] == 0) { bare = I(x, cy); break; }
        for (int k = 0; k < 16; k++) plain_[I(x + (k & 3), y + (k >> 2))] = bare;
      }
      model(x, y);
      if (block(x, y, 0x413) && block(x, y + 2, 0x41b) && x > 0 && y + 3 < h_) {  // a mailbox
        claim(x, y, 2, 3, kMailbox);
        for (int k = 0; k < 6; k++) plain_[I(x + (k & 1), y + (k >> 1))] = I(x - 1, y + 2);
      }
      int t = tile(x, y);
      if (t == 0x188 && tile(x, y + 1) == 0x198) claim(x, y, 1, 2, kPost), plain_[I(x, y)] = plain_[I(x, y + 1)] = I(x, y);
      if (t == 0x18a && tile(x, y + 1) == 0x19a) claim(x, y, 1, 2, kPostWithRail), plain_[I(x, y)] = plain_[I(x, y + 1)] = I(x, y);
      if (t == 0x189 && tile(x, y + 1) == 0x199) claim(x, y, 1, 1, kRail), attr_[I(x, y + 1)] = 0;
      if (!s.dark_world && t == 0x126 && tile(x + 1, y) == 0x126 && tile(x, y + 1) == 0x136 && tile(x + 1, y + 1) == 0x136 && tile(x, y + 2) == 0x10c && tile(x + 1, y + 2) == 0x10c && y > 0) {
        claim(x, y, 2, 3, kMooring);  // the thick posts that hold the hanging bridges
        for (int k = 0; k < 6; k++) plain_[I(x + (k & 1), y + (k >> 1))] = I(x, y - 1);
      }
      if (((x | y) & 1) && t == 0x100 && tile(x + 1, y) == 0x156 && tile(x + 1, y + 1) == 0x166 && tile(x, y + 3) == 0x101 && tile(x + 1, y + 3) == 0x111) {  // a rock pile between two blocks
        claim(x, y, 4, 4, kRockPile);
        for (int k = 0; k < 16; k++) plain_[I(x + (k & 3), y + (k >> 2))] = I(x, y);
      }
      if (s.dark_world && t == 0x128 && tile(x + 1, y) == 0x143 && tile(x + 1, y + 1) == 0x153 && tile(x, y + 3) == 0x139 && tile(x + 1, y + 3) == 0x135 && attr_[I(x, y)] != kHd2dAttr_Prop) {
        claim(x, y, 4, 4, kRockPile);
        for (int k = 0; k < 16; k++) plain_[I(x + (k & 3), y + (k >> 2))] = I(x, y);
      }
      if (attr_[I(x, y)] == 0x57 && t == 0x184 && tile(x + 1, y + 1) == 0x185 && tile(x + 1, y + 2) == 0x19e && tile(x + 2, y + 2) == 0x19e) {  // five heavy stones
        claim(x, y, 4, 4, kStonePile);
        for (int k = 0; k < 16; k++) plain_[I(x + (k & 3), y + (k >> 2))] = I(x, y);
      }
      if (t == 0x182 && tile(x + 1, y) == 0x182 && tile(x, y + 1) == 0x192 && tile(x + 1, y + 1) == 0x192) {
        claim(x, y, 2, 2, kSign);
        for (int k = 0; k < 4; k++) plain_[I(x + (k & 1), y + (k >> 1))] = I(x, y);
      }
      if (t == 0x126 && tile(x + 1, y) == 0x127 && tile(x, y + 1) == 0x136 && tile(x + 1, y + 1) == 0x137 && tile(x + 3, y) == 0x126 && attr_[I(x, y)] == 0x02 && y + 3 < h_) {  // a trough
        claim(x, y, 4, 3, kTrough);
        for (int k = 0; k < 12; k++) plain_[I(x + (k & 3), y + (k >> 2))] = I(x, y + 3);
      }
      const bool pyramid = s.dark_world && from_[I(x, y)] >= 192 * 512 && from_[I(x, y)] < 320 * 512 && from_[I(x, y)] % 512 >= 192 && from_[I(x, y)] % 512 < 320;
      if (pyramid && t == 0x16e && tile(x + 1, y) == 0x16f && tile(x + 3, y) == 0x16e && tile(x, y + 1) == 0x150 && tile(x, y + 4) == 0x156) {  // a statue of the pyramid
        claim(x, y, 4, 6, kStonePart);
        props_.push_back({ I(x, y + 5), kStatue });
      }
      if (pyramid && t == 0x126 && tile(x + 1, y) == 0x127 && tile(x, y + 1) == 0x136 && tile(x + 1, y + 1) == 0x137) claim(x, y, 2, 2, kBall);  // a ball on a square foot
      if (t == 0x14c && tile(x + 1, y) == 0x14d && tile(x + 4, y) == 0x17d && tile(x + 11, y) == 0x14c && tile(x, y + 3) == 0x161 && y > 0 && y + 6 < h_) {  // two pillars and the beam on them
        claim(x, y, 12, 7, kStonePart);
        props_.push_back({ I(x, y + 6), kGate });
        for (int k = 0; k < 84; k++) plain_[I(x + k % 12, y + k / 12)] = I(x, y - 1);
      }
      const bool castle = !s.dark_world && from_[I(x, y)] >= 192 * 512 && from_[I(x, y)] < 282 * 512 && from_[I(x, y)] % 512 >= 214 && from_[I(x, y)] % 512 < 298;
      if (castle && t == 0x166 && tile(x + 1, y) == 0x121 && tile(x + 3, y) == 0x166 && tile(x, y + 6) == 0x128) claim(x, y, 4, 7, kTurret);
      if (castle && t == 0x106 && tile(x + 1, y) == 0x137 && tile(x + 2, y) == 0x106 && tile(x, y + 1) == 0x116) {  // a clipped hedge
        int rows = 2;
        while (rows < 16 && tile(x, y + rows - 1) != 0x136 && tile(x, y + rows) != -1) rows++;
        claim(x, y, 3, rows, kHedge);
      }
      if (castle && t == 0x14e && tile(x + 1, y) == 0x14e && tile(x, y + 1) == 0x15e && tile(x, y + 2) == 0x13b) claim(x, y, 2, 3, kTopiary);
      if (t == 0x14f && tile(x + 1, y) == 0x14f && tile(x, y + 1) == 0x15f && tile(x, y + 2) == 0x16d && attr_[I(x, y)] == 0x44) claim(x, y, 2, 3, kCactus);
      if (t == 0x115 && x > 0 && tile(x + 1, y) == 0x115 && tile(x, y + 1) == 0x125 && tile(x, y + 2) == 0x105 && tile(x, y + 3) == 0x114 && tile(x - 1, y) == 0x12f) claim(x - 1, y, 4, 4, kSkeleton);
      if (from_[I(x, y)] == 445 * 512 + 30 && !s.dark_world) yard_ = I(x, y);
      if (t == 0x124 && tile(x + 1, y) == 0x124 && tile(x, y + 1) == 0x0e3 && tile(x + 1, y + 1) == 0x0e3 && (tile(x, y + 2) & 0x3ff) == 0x0e3) claim(x, y, 2, 3, kTablet);
      // The three stone heads of the desert palace. The ramps out of their mouths are ground.
      if (!s.dark_world && t == 0x15a && x > 1 && tile(x + 1, y) == 0x15b && x + 6 < w_ && y + 9 < h_ && (tile(x - 2, y + 1) == 0x148 || tile(x - 1, y + 1) == 0x14c)) {
        const bool big = tile(x - 2, y + 1) == 0x148, tongue = tile(x, y + 6) == 0x16a;
        const int last = big ? 7 : 6;
        for (int cy = 0; cy <= last + 1; cy++)
          for (int cx = big ? -2 : -1; cx < (big ? 6 : 5); cx++) {
            const bool middle = cx >= 0 && cx < 4;
            if (cy == 0 ? !middle : cy < last ? false : big ? (cy == last && (middle || cx == -2 || cx == 5)) || cy > last : tongue ? cy > last && !middle : (cy > last || middle)) continue;
            claim(x + cx, y + cy, 1, 1, cx == 0 && cy == 0 ? kStoneHead : kStonePart);
          }
      }
      if (castle && t == 0x118 && tile(x + 1, y) == 0x118 && tile(x, y - 1) == 0x108) {  // a block beside a door
        int rows = 1;
        while (rows < 6 && tile(x, y + rows - 1) != 0x128) rows++;
        claim(x, y, 2, rows, kPlinth);
      }
      if ((x | y) & 1) continue;
      if (block(x, y, 0x21b)) claim(x, y, 2, 2, kPeg);
      if (block(x, y, 0x74c) && y > 0 && y + 2 < h_) {  // the top of the skull is drawn on the wall behind it
        claim(x, y, 2, 2, kSkull);
        for (int k = 0; k < 4; k++) plain_[I(x + (k & 1), y + (k >> 1))] = I(x, y + 2);
      }
      if (block(x, y, 0x410)) {
        claim(x, y, 2, 2, kPot);
        for (int k = 0; k < 4; k++) plain_[I(x + (k & 1), y + (k >> 1))] = I(x, y);
      }
      auto lawn = [&](int below) {  // the first free cell below, its ground goes on under the thing
        for (int cy = y + below; cy < std::min(y + below + 4, h_); cy++)
          if (attr_[I(x, cy)] == 0) return I(x, cy);
        return I(x, y);
      };
      if (block(x, y, 0x422) && block(x + 2, y, 0x423)) {
        claim(x, y, 4, 2, kTable);
        const int bare = lawn(2);
        for (int k = 0; k < 8; k++) plain_[I(x + (k & 3), y + (k >> 2))] = bare;
      }
      if (attr_[I(x, y)] != kHd2dAttr_Prop && block(x, y, 0x3e3) && block(x + 2, y, 0x3e4) && block(x, y + 2, 0x3e5) && block(x + 2, y + 2, 0x3e6)) {  // a well
        claim(x, y, 4, 4, kWell);
        const int bare = lawn(4);
        for (int k = 0; k < 16; k++) plain_[I(x + (k & 3), y + (k >> 2))] = bare;
      }
      auto big = [&](int a, int b, int c, int d) { return block(x, y, a) && block(x + 2, y, b) && block(x, y + 2, c) && block(x + 2, y + 2, d); };
      bool tree = big(0x3c3, 0x3c4, 0x3c7, 0x3c8) || big(0x429, 0x42a, 0x42b, 0x42c);
      if (attr_[I(x, y)] != kHd2dAttr_Prop && (tree || big(0x13a, 0x13b, 0x142, 0x143))) {
        claim(x, y, 4, 4, !tree ? kRockPile : s.dark_world ? kDarkLittleTree : kLittleTree);
        for (int k = 0; k < 16; k++) plain_[I(x + (k & 3), y + (k >> 2))] = I(x, y);
      }
      // The weathercock of Kakariko, on its base. Later only the knob is left.
      if (block(x, y, 0xe24)) claim(x, y, 2, 1, kVane);
      if (block(x, y, 0x439) && y >= 2 && x >= 1 && x + 2 < w_) claim(x - 1, y - 2, 4, 3, kVaneWithBird);
    }
  }
}

// A box with an upper side and a front that lie below each other in the drawing. Without
// rows for the upper side (v1 = v2) it stays open, for boxes with something on them.
void AppendHead(std::vector<Vertex> &out, const HeadShape &s) {
  const int wide = s.wide, rows = s.rows;
  auto inside = [&](int px, int py) { return px >= 0 && py >= 0 && px < wide && py < rows && s.in[py * wide + px]; };
  std::vector<int> last(wide, -1);
  for (int k = 0; k < wide * rows; k++)
    if (s.in[k]) last[k % wide] = k / wide + 1;
  std::vector<float> foot(wide + 1, 0.0f);  // the row its front stands on, for each line between two columns
  auto part = [&](int c) { return (c >= s.ramp0) + (c >= s.ramp1); };
  for (int px = 0; px <= wide; px++) {
    float sum = 0, count = 0;
    const int own = std::min(px, wide - 1);
    for (int c = std::max(px - 3, 0); c < std::min(px + 3, wide); c++)
      if (last[c] >= 0 && part(c) == part(own)) sum += last[c], count++;
    if (count > 0) foot[px] = sum / count;
  }
  std::vector<float> half(rows + 1, 1.0f);  // how far it reaches to the sides, for each line between two rows
  for (int py = 0; py <= rows; py++) {
    float sum = 0, count = 0;
    for (int r = std::max(py - 4, 0); r < std::min(py + 4, rows); r++) {
      int far = 0;
      for (int px = 0; px < wide; px++)
        if (s.in[r * wide + px]) far = std::max(far, std::max(wide / 2 - px, px + 1 - wide / 2));
      if (far > 0) sum += far, count++;
    }
    if (count > 0) half[py] = sum / count;
  }
  auto high = [&](float px, float py) {
    const int c = std::max(0, std::min(wide, (int)std::lround(px))), l = std::max(0, std::min(rows, (int)std::lround(py)));
    const float a = std::min(std::fabs(px - wide * 0.5f) / half[l], 1.0f), back = std::max(0.0f, wide / 4 - py) / (wide / 4);
    const float roof = s.tall * (0.1f + 0.9f * std::sqrt(1 - a * a * a)) * (1 - 0.7f * back * back), front = std::max(foot[c] - py, 0.0f);
    const float d = std::max(12 - std::fabs(roof - front), 0.0f);
    return std::max(std::min(roof, front) - d * d / 48, 0.0f);
  };
  auto put = [&](float px, float py, float h, float nx, float ny, float nz) {
    return Vertex{ s.x + px, s.level + h, s.z + py + s.level + h, s.u + px, s.v + py, nx, ny, nz, s.material, 0, 0, 0, 0, 0 };
  };
  auto limit = [&](Vertex &v, int px, int py) { v.u0 = s.u + px, v.v0 = s.v + py, v.u1 = v.u0 + 1, v.v1 = v.v0 + 1; };
  for (int py = 0; py < rows; py++) {
    for (int px = 0; px < wide; px++) {
      if (!inside(px, py)) continue;
      Vertex q[4];
      float h[4];
      for (int k = 0; k < 4; k++) {
        const float vx = px + (k > 1), vy = py + (k == 1 || k == 2);
        h[k] = high(vx, vy);
        const float dx = (high(vx + 2, vy) - high(vx - 2, vy)) / 4, hu = high(vx, vy - 1), hd = high(vx, vy + 1), dz = std::max(2 + hd - hu, 0.05f), nz = (hu - hd) / dz;
        const float len = std::sqrt(dx * dx + 1 + nz * nz);
        q[k] = put(vx, vy, h[k], -dx / len, 1 / len, nz / len);
        limit(q[k], px, py);
      }
      if (s.line[py * wide + px] && std::max(std::fabs(h[0] - h[3]), std::fabs(h[1] - h[2])) > 2) {  // a black line would become a black wall
        const int in = px < wide / 2 ? 1 : -1;
        for (int c = px + in; inside(c, py) && std::abs(c - px) < 8; c += in) {
          if (s.line[py * wide + c]) continue;
          for (Vertex &v : q) v.u += c - px, limit(v, c, py);
          break;
        }
      }
      if (s.hole.empty() || !s.hole[py * wide + px]) out.insert(out.end(), { q[0], q[1], q[2], q[0], q[2], q[3] });
      static const int kNext[4][2] = { { -1, 0 }, { 0, 1 }, { 1, 0 }, { 0, -1 } };
      for (int k = 0; k < 4; k++) {  // down to the ground along its outline, in the colour next to the black line
        const int o = (k + 1) & 3;
        if (inside(px + kNext[k][0], py + kNext[k][1]) || h[k] + h[o] < 0.2f) continue;
        int cx = px, cy = py;
        for (int far = 1; far < 8; far++) {
          const int ax = px - kNext[k][0] * far, ay = py - kNext[k][1] * far;
          if (!inside(ax, ay)) break;
          if (!s.line[ay * wide + ax]) { cx = ax, cy = ay; break; }
        }
        Vertex a = q[k], b = q[o];
        for (Vertex *v : { &a, &b }) {
          v->nx = kNext[k][0] * 0.9f, v->ny = 0.4f, v->nz = kNext[k][1] * 0.9f;
          v->u = s.u + cx + 0.5f, v->v = s.v + cy + 0.5f, limit(*v, cx, cy);
        }
        Vertex c = a, d = b;
        c.y = d.y = s.level;
        out.insert(out.end(), { a, c, d, a, d, b });
      }
    }
  }
}

void Terrain::EmitBox(float x1, float x2, float zb, float zf, float low, float high, float u1, float v1, float v2, float v3) {
  const float u2 = u1 + x2 - x1;
  auto at = [&](float x, float y, float z, float u, float v, float nx, float ny, float nz) {
    return Vertex{ x, y, z, u, v, nx, ny, nz, kMatObject, 0, u1, v1, u2, v3 };
  };
  if (v2 > v1) Quad(at(x1, high, zb, u1, v1, 0, 1, 0), at(x1, high, zf, u1, v2, 0, 1, 0), at(x2, high, zf, u2, v2, 0, 1, 0), at(x2, high, zb, u2, v1, 0, 1, 0));
  for (int side = -1; side <= 1; side += 2) {
    float z = side > 0 ? zf : zb, x = side > 0 ? x2 : x1, d = std::min(zf - zb, u2 - u1), n = (float)side;
    Quad(at(x1, high, z, u1, v2, 0, 0, n), at(x1, low, z, u1, v3, 0, 0, n), at(x2, low, z, u2, v3, 0, 0, n), at(x2, high, z, u2, v2, 0, 0, n));
    Quad(at(x, high, zb, u1, v2, n, 0, 0), at(x, low, zb, u1, v3, n, 0, 0), at(x, low, zf, u1 + d, v3, n, 0, 0), at(x, high, zf, u1 + d, v2, n, 0, 0));
  }
}

// A signpost: x is the left edge of its drawing, z where it stands.
void AppendSign(std::vector<Vertex> &out, float x, float z, float level, float u, float v, float material) {
  // A post with a knob, the board and a thick plank as its roof. All of it leans a little towards
  // the camera, or it would stand askew at the sides of the picture.
  struct Spot { float x, h, z, u, v; };
  auto face = [&](Spot a, Spot b, Spot c, Spot d, float nx, float ny, float nz) {  // from the upper left one to the left
    const float ul = std::min({ a.u, b.u, c.u, d.u }), ur = std::max({ a.u, b.u, c.u, d.u }), vl = std::min({ a.v, b.v, c.v, d.v }), vr = std::max({ a.v, b.v, c.v, d.v });
    auto at = [&](const Spot &p) { return Vertex{ x + p.x, level + p.h * 0.8f, z + p.z, u + p.u, v + p.v, nx, ny, nz, material, std::max(p.h, 0.01f) * 0.8f, u + ul, v + vl, u + ur, v + vr }; };
    out.insert(out.end(), { at(a), at(b), at(c), at(a), at(c), at(d) });
  };
  // ua: where its columns begin in the drawing, va..vb the rows of its front, side: the column for its sides
  auto front = [&](float xa, float xb, float deep, float low, float high, float ua, float va, float vb) {
    const float ub = ua + xb - xa;
    face({ xa, high, deep, ua, va }, { xa, low, deep, ua, vb }, { xb, low, deep, ub, vb }, { xb, high, deep, ub, va }, 0, 0, 1);
    face({ xb, high, -deep, ub, va }, { xb, low, -deep, ub, vb }, { xa, low, -deep, ua, vb }, { xa, high, -deep, ua, va }, 0, 0, -1);
  };
  auto sides = [&](float xa, float xb, float deep, float low, float high, float side, float va, float vb) {
    face({ xa, high, -deep, side, va }, { xa, low, -deep, side, vb }, { xa, low, deep, side + 1, vb }, { xa, high, deep, side + 1, va }, -1, 0, 0);
    face({ xb, high, deep, side, va }, { xb, low, deep, side, vb }, { xb, low, -deep, side + 1, vb }, { xb, high, -deep, side + 1, va }, 1, 0, 0);
  };
  auto top = [&](float xa, float xb, float deep, float high, float ua, float va, float vb) {
    const float ub = ua + xb - xa;
    face({ xa, high, -deep, ua, va }, { xa, high, deep, ua, vb }, { xb, high, deep, ub, vb }, { xb, high, -deep, ub, va }, 0, 1, 0);
  };
  // The corners are missing in the drawing. The black line goes on there, or one could look into it.
  auto line = [&](float xa, float xb, float deep, float low, float high) {
    face({ xa, high, deep, 4, 12 }, { xa, low, deep, 4, 13 }, { xb, low, deep, 12, 13 }, { xb, high, deep, 12, 12 }, 0, 0, 1);
    sides(xa, xb, deep, low, high, 4, 12, 13);
  };
  front(6, 10, 0.8f, -1, 4, 6, 13, 15), sides(6, 10, 0.8f, -1, 4, 6, 13, 15);  // the post
  front(1, 15, 1, 4, 10.5f, 1, 5.5f, 12), sides(1, 15, 1, 4, 10.5f, 2, 7, 12), line(1, 15, 1, 3, 4);  // the board
  static const float kPlank[3][3] = { { 0, 6, 0 }, { 6, 10, 2 }, { 10, 16, 10 } };  // without the knob drawn on it
  for (const float (&p)[3] : kPlank) front(p[0], p[1], 2, 9.5f, 12.5f, p[2], 3, 6), top(p[0], p[1], 2, 12.5f, p[2], 2, 4);
  sides(0, 16, 2, 9.5f, 12.5f, 2, 2, 5);
  face({ 0, 13.3f, -2, 4, 12 }, { 0, 12.5f, -2, 4, 13 }, { 16, 12.5f, -2, 12, 13 }, { 16, 13.3f, -2, 12, 12 }, 0, 0, 1);  // the line behind it
  front(6, 10, 1.2f, 12.5f, 14.5f, 6, 1, 3), sides(6, 10, 1.2f, 12.5f, 14.5f, 6, 1, 3), top(6, 10, 1.2f, 14.5f, 6, 0, 3);  // the knob
}

constexpr int kAcross = 3, kDeep = 3, kBladeVertices = kAcross * kDeep * 15;  // of one cell

// High grass that can be cut: blades that stand on their drawing. nx tells the shader how far a point
// sways in the wind. The colours are the three of the drawing: dark, light and the lawn around it.
// Small things that lie on open ground: the crystals of Death Mountain, the stones on the paths of the light world.
// Outline of the foot in pixels of the drawing, clockwise from the left end of the back edge. shows: how far from the
// middle the drawing is read at the foot, so that nothing of the ground around it gets onto the sides.
struct LitterShape { float height, top, shows, foot[8][2]; };
static const LitterShape kLitter[] = {
  { 1.1f, 0.72f, 0.82f, { { 3, 1 }, { 6, 1 }, { 8, 3 }, { 8, 6 }, { 6, 8 }, { 3, 8 }, { 1, 6 }, { 1, 3 } } },          // large crystal
  { 0.8f, 0.66f, 0.72f, { { 4, 3 }, { 6, 3 }, { 7, 4 }, { 7, 6 }, { 6, 7 }, { 4, 7 }, { 3, 6 }, { 3, 4 } } },          // small crystal
  { 0.5f, 0.66f, 0.85f, { { 0.5f, 0 }, { 1.5f, 0 }, { 2, 0.5f }, { 2, 1.5f }, { 1.5f, 2 }, { 0.5f, 2 }, { 0, 1.5f }, { 0, 0.5f } } },  // splinter
  { 1.0f, 0.74f, 0.94f, { { 2, 2 }, { 6, 2 }, { 8, 4 }, { 8, 6 }, { 6.5f, 8 }, { 1.5f, 8 }, { 0, 6 }, { 0, 4 } } },    // large stone
  { 0.75f, 0.70f, 0.90f, { { 1, 2 }, { 4, 2 }, { 5, 3 }, { 5, 5 }, { 4, 6 }, { 1, 6 }, { 0, 5 }, { 0, 3 } } },          // small stone
};

void Terrain::FindLitter(const Hd2dScene &s) {
  litter_.assign(w_ * h_, 0);
  if (s.dark_world) return;  // the same numbers are drawn differently there
  int lawn = -1;
  for (int i = 0; i < w_ * h_; i++) {
    const int t = s.words[i] & 0xdfff;
    if (t == 0x15de && lawn < 0) lawn = i;
    if (attr_[i] == kHd2dAttr_Prop) continue;
    litter_[i] = t == 0x15de ? 1 : t == 0x15d5 ? 2 : (t & 0x7fff) == 0x08bb ? 3 : t == 0x08ab ? 4 : 0;
    if (litter_[i] && t & 0x8000) litter_[i] |= 8;  // upside down
  }
  for (int i = 0; i < w_ * h_; i++)
    if (litter_[i]) plain_[i] = litter_[i] == 2 ? lawn : i;
}

void Terrain::EmitLitter(int x, int y, int what) {
  auto solid = [&](const LitterShape &shape) {
    const bool turned = what & 8;
    float mx = 0, my = 0;
    for (const auto &c : shape.foot) mx += c[0] / 8, my += (turned ? 8 - c[1] : c[1]) / 8;
    const float px = x0_ + x * kCell, py = y0_ + y * kCell, u = x * kCell, v = y * kCell, level = GroundAt(px + mx, py + my);
    auto corner = [&](int k, bool top) {
      const float *c = shape.foot[turned ? (13 - k) & 7 : k & 7];
      const float dx = c[0] - mx, dy = (turned ? 8 - c[1] : c[1]) - my, far = top ? shape.top : 1, seen = top ? shape.top : shape.shows;
      const float g = top ? level + shape.height : GroundAt(px + c[0], py + my + dy) - 0.2f;
      return Vertex{ px + mx + dx * far, g, py + my + dy * far + level, u + mx + dx * seen, v + my + dy * seen, 0, 1, 0, kMatObject, 0, u, v, u + kCell, v + kCell };
    };
    Vertex foot[8], top[8];
    for (int k = 0; k < 8; k++) foot[k] = corner(k, false), top[k] = corner(k, true);
    Quad(top[7], top[0], top[1], top[2]), Quad(top[6], top[7], top[2], top[3]), Quad(top[5], top[6], top[3], top[4]);
    for (int k = 0; k < 8; k++) {
      const int next = (k + 1) & 7;
      const float ex = foot[next].x - foot[k].x, ez = foot[next].z - foot[k].z, el = std::sqrt(ex * ex + ez * ez), ox = ez / el, oz = -ex / el;
      const float run = (foot[k].x - top[k].x) * ox + (foot[k].z - top[k].z) * oz, len = std::sqrt(run * run + shape.height * shape.height);
      Vertex q[4] = { top[k], foot[k], foot[next], top[next] };
      for (Vertex &p : q) p.nx = ox * shape.height / len, p.ny = run / len, p.nz = oz * shape.height / len;
      Quad(q[0], q[1], q[2], q[3]);
    }
  };
  const int kind = what & 7;
  if (kind == 1) solid(kLitter[0]);
  if (kind == 2) solid(kLitter[1]), solid(kLitter[2]);
  if (kind >= 3) solid(kLitter[kind]);
}

void Terrain::EmitGrass(int x, int y, int quarter) {
  const int left = x - (quarter & 1), top = y - (quarter >> 1);
  if (left < 0 || top < 0) return;
  const float u = left * kCell, v = top * kCell, dark = u + 2.5f, light = u + 1.5f, lawn = u + 0.5f;
  uint32_t seed = (uint32_t)(x + x0_ / 8) * 73856093u ^ (uint32_t)(y + y0_ / 8) * 19349663u;
  auto random = [&] { seed = seed * 1664525u + 1013904223u; return (seed >> 16) / 65536.0f; };
  for (int k = 0; k < kAcross * kDeep; k++) {
    const float px = (k % kAcross + 0.1f + 0.8f * random()) * kCell / kAcross, py = (k / kAcross + 0.1f + 0.8f * random()) * kCell / kDeep;
    const float wx = x0_ + x * kCell + px, wy = y0_ + y * kCell + py, g = GroundAt(wx, wy);
    const float high = 4.5f + 3.5f * random(), wide = 0.8f + 0.4f * random(), bend = (random() - 0.5f) * 4, turn = (random() - 0.5f) * 0.8f;
    const float tip = random() < 0.45f ? lawn : light, knee = random() < 0.5f ? light : dark;
    auto at = [&](float side, float up, float c) {
      return Vertex{ wx + side * wide + bend * up * up, g + high * up, wy + g + side * turn, c, v + 0.5f, up * up, 1, high * up, kMatBlade, 0, u, v, u + 16, v + 16 };
    };
    const Vertex a = at(-1, 0, dark), b = at(1, 0, dark), c = at(0.85f, 0.45f, dark), d = at(-0.85f, 0.45f, dark);
    const Vertex e = at(-0.85f, 0.45f, knee), f = at(0.85f, 0.45f, knee), h = at(0.6f, 0.75f, knee), i = at(-0.6f, 0.75f, knee);
    verts_.insert(verts_.end(), { a, b, c, a, c, d, e, f, h, e, h, i, at(-0.6f, 0.75f, tip), at(0.6f, 0.75f, tip), at(0, 1, tip) });
  }
}

void Terrain::EmitProp(int x, int y, int shape) {
  const float u = x * kCell, v = y * kCell, wx = x0_ + u, wy = y0_ + v;
  Vertex style{};
  style.material = kMatObject, style.u0 = u, style.v0 = v, style.u1 = u + 16, style.v1 = v + 16;
  auto round = [&](const Ring *ring, int n, float px, float py, float up, float lobe = 0, bool octagon = false) {  // px, py: the centre of its foot in the drawing
    float g = std::max(GroundAt(wx + px, wy + py), GroundAt(wx + px, wy + py + ring[0].r));  // where the ground falls away its front stays visible
    AppendRound(verts_, ring, n, wx + px, wy + py + g, g + up, u + px, v, style, lobe, octagon);
  };
  if (shape == kRoot) {  // it swells from its outline towards the middle, across the borders of its cells
    const int line = w_ * 8, left = x * 8, top = y * 8;
    if (root_ground_ < 0) return;
    auto on = [&](int px, int py) {
      const int cx = left + px, cy = top + py;
      return cx >= 0 && cy >= 0 && cx < line && cy < h_ * 8 && attr_[I(cx / 8, cy / 8)] == kHd2dAttr_Prop && paint_[cy * line + cx] != paint_[root_ground_];
    };
    float high[11][11];
    for (int vy = -1; vy < 10; vy++)
      for (int vx = -1; vx < 10; vx++) {
        float near = 9;
        for (int k = 0; k < 64; k++) {
          const float dx = (k & 7) - 3.5f, dy = (k >> 3) - 3.5f;
          if (dx * dx + dy * dy < near && !on(vx + (k & 7) - 4, vy + (k >> 3) - 4)) near = dx * dx + dy * dy;
        }
        high[vy + 1][vx + 1] = 1.3f * std::sqrt(near) - 0.4f;
      }
    const float g = GroundAt(wx + 4, wy + 4) + 0.1f;
    for (int k = 0; k < 64; k++) {
      const int px = k & 7, py = k >> 3;
      if (!on(px, py)) continue;
      Vertex q[4];
      for (int c = 0; c < 4; c++) {
        const int vx = px + (c > 1), vy = py + (c == 1 || c == 2);
        const float h = high[vy + 1][vx + 1], dx = (high[vy + 1][vx + 2] - high[vy + 1][vx]) * 0.5f, dy = (high[vy + 2][vx + 1] - high[vy][vx + 1]) * 0.5f;
        const float ny = std::max(1 + dy, 0.02f), len = std::sqrt(dx * dx + ny * ny + dy * dy);
        q[c] = Vertex{ wx + vx, g + h, wy + vy + g + h, u + vx, v + vy, -dx / len, ny / len, -dy / len, kMatObject, 0, u + px, v + py, u + px + 1, v + py + 1 };
      }
      Quad(q[0], q[1], q[2], q[3]);
    }
  } else if (shape == kTower) {
    EmitTower(from_[I(x, y)] >= 0 && dark_);
  } else if (shape == kModel) {
    const Model &m = kModels[models_[I(x, y)]];
    if (!FitsModel(x, y, m.w, m.h)) return;
    if (!strcmp(m.name, "lamp")) {
      const float px = x0_ + x * 8 + 8.0f, py = y0_ + y * 8 + 30.0f, g = GroundAt(px, py + 4);
      fires_.push_back({ px, g + 24, py + g - 6, kLampLight });
    }
    if (!strcmp(m.name, "eagle")) {  // the head stands upright on a plinth, its face to the south
      const float g = GroundAt(wx + 16, wy + 24), foot = wy + 30 + g;
      auto at = [&](float px, float h, float z, float tu, float tv, float nx, float ny, float nz) {
        return Vertex{ wx + px, g + h, z, u + tu, v + tv, nx, ny, nz, kMatObject, 0, u, v, u + 32, v + 32 };
      };
      // The plinth, cut from the plain stone at the rim of the drawing.
      auto flat = [&](Vertex a, Vertex b, Vertex c, Vertex d) { Quad(a, b, c, d); };
      flat(at(1, 6, foot, 6, 26.5f, 0, 0, 1), at(1, -1, foot, 6, 30, 0, 0, 1), at(31, -1, foot, 26, 30, 0, 0, 1), at(31, 6, foot, 26, 26.5f, 0, 0, 1));
      flat(at(1, 6, foot - 15, 6, 26, 0, 1, 0), at(1, 6, foot, 6, 29, 0, 1, 0), at(31, 6, foot, 26, 29, 0, 1, 0), at(31, 6, foot - 15, 26, 26, 0, 1, 0));
      for (int side = -1; side <= 1; side += 2)
        flat(at(16 + 15 * side, 6, foot - 15, 7, 27, side, 0, 0), at(16 + 15 * side, -1, foot - 15, 7, 30, side, 0, 0), at(16 + 15 * side, -1, foot, 12, 30, side, 0, 0), at(16 + 15 * side, 6, foot, 12, 27, side, 0, 0));
      const float front = foot - 3, back = foot - 12;
      auto crown = [&](float px) { const float t = (px - 16) / 14.5f; return 27 + 9 * std::sqrt(std::max(1 - t * t, 0.0f)); };
      auto row = [](float h) { return std::min(std::max((36 - h) * 31 / 30.0f, 0.5f), 31.5f); };
      for (float a = 2; a < 29.5f; a += 1) {
        const float b = a + 1, ha = crown(a), hb = crown(b), slope = hb - ha, len = std::sqrt(1 + slope * slope);
        const float nx = -slope / len, ny = 1 / len;
        flat(at(a, ha, front, a, row(ha), 0, 0, 1), at(a, 6, front, a, 31, 0, 0, 1), at(b, 6, front, b, 31, 0, 0, 1), at(b, hb, front, b, row(hb), 0, 0, 1));
        flat(at(b, hb, back, b, 2, 0, 0, -1), at(b, 6, back, b, 14, 0, 0, -1), at(a, 6, back, a, 14, 0, 0, -1), at(a, ha, back, a, 2, 0, 0, -1));
        flat(at(a, ha, back, a, 2, nx, ny, 0), at(a, ha, front, a, 7, nx, ny, 0), at(b, hb, front, b, 7, nx, ny, 0), at(b, hb, back, b, 2, nx, ny, 0));
      }
      for (int side = -1; side <= 1; side += 2) {
        const float px = side < 0 ? 2 : 30, h = crown(px), tu = side < 0 ? 2 : 26;
        flat(at(px, h, back, tu, 6, side, 0, 0), at(px, 6, back, tu, 27, side, 0, 0), at(px, 6, front, tu + 4, 27, side, 0, 0), at(px, h, front, tu + 4, 6, side, 0, 0));
      }
      return;
    }
    const int wide = m.w * 8, rows = m.h * 8, line = w_ * 8;
    auto colour = [&](int px, int py) { return paint_[(y * 8 + py) * line + x * 8 + px]; };
    // Its outline: everything the ground around does not reach.
    std::vector<uint8_t> in(wide * rows, 1), bare(256, 0);
    if (m.place >= 0) {  // around it the drawing goes on as ground
      for (int py = 0; py < rows; py++) {
        for (int px = 0; px < wide; px++) {
          auto open = [&](int c) {
            if (c >= wide || !raised_[I(x + c / 8, y + py / 8)]) return false;
            for (int p = 0; p < m.num_parts; p++)
              if (c >= m.parts[p].x0 && c < m.parts[p].x1 && py >= m.parts[p].y0 && py < m.parts[p].y1) return false;
            return true;
          };
          int run = 0;
          while (run < 8 - px % 8 && open(px + run)) run++;
          if (run == 0) continue;
          Vertex q[4];
          for (int k = 0; k < 4; k++) {
            const float vx = px + (k > 1 ? run : 0), vy = py + (k == 1 || k == 2), g = GroundAt(wx + vx, wy + vy) + 0.05f;
            q[k] = Vertex{ wx + vx, g, wy + vy + g, u + vx, v + vy, 0, 1, 0, kMatGround, 0, u + px, v + py, u + px + run, v + py + 1 };
          }
          Quad(q[0], q[1], q[2], q[3]);
          px += run - 1;
        }
      }
    }
    for (int k = 0; k < 6 && m.ground[k][0] >= 0; k++) bare[colour(m.ground[k][0], m.ground[k][1])] = 1;
    std::vector<int> queue;
    auto leave = [&](int px, int py) {
      if (px < 0 || py < 0 || px >= wide || py >= rows || !in[py * wide + px] || !bare[colour(px, py)]) return;
      in[py * wide + px] = 0, queue.push_back(py * wide + px);
    };
    for (int px = 0; px < wide; px++) leave(px, 0), leave(px, rows - 1);
    for (int py = 0; py < rows; py++) leave(0, py), leave(wide - 1, py);
    for (int k = 0; m.holes && k < wide * rows; k++) leave(k % wide, k / wide);
    for (size_t q = 0; q < queue.size(); q++) {
      const int px = queue[q] % wide, py = queue[q] / wide;
      leave(px - 1, py), leave(px + 1, py), leave(px, py - 1), leave(px, py + 1);
    }
    float g = -1e9f;  // where the ground falls away its front stays visible
    for (int c = 0; c <= m.w; c++) g = std::max(g, GroundAt(wx + c * (wide - 0.1f) / m.w, wy + rows - 4));
    if (m.place >= 0) {
      g = -1e9f;
      for (int p = 0; p < m.num_parts; p++) g = std::max(g, GroundAt(wx + (m.parts[p].x0 + m.parts[p].x1) * 0.5f, wy + m.parts[p].y1 + 4));
    }
    AppendModel(verts_, m, in, wx, wy, g, u, v, kMatObject);
  } else if (shape == kTrough) {
    const float g = GroundAt(wx + 16, wy + 20), z = wy + g, high = 6, water = 4;  // z: where the drawing lies on the ground
    auto level = [&](float xa, float xb, float za, float zb, float h, float va, float vb) {
      auto at = [&](float px, float pz, float pv) { return Vertex{ wx + px, g + h, z + pz, u + px, v + pv, 0, 1, 0, kMatObject, 0, u, v, u + 32, v + 16 }; };
      Quad(at(xa, za, va), at(xa, zb, vb), at(xb, zb, vb), at(xb, za, va));
    };
    level(0, 32, high, 3 + high, high, 0, 3), level(0, 32, 14 + high, 16 + high, high, 14, 16);
    level(0, 4, 3 + high, 14 + high, high, 3, 14), level(28, 32, 3 + high, 14 + high, high, 3, 14);
    level(4, 28, 5 + water, 14 + water, water, 5, 14), level(4, 28, 14 + water, 14 + high, water, 13.5f, 13.5f);
    auto back = [&](float px, float h, float pv) { return Vertex{ wx + px, g + h, z + 3 + high, u + px, v + pv, 0, 1, 0, kMatObject, 0, u, v, u + 32, v + 16 }; };
    Quad(back(4, high, 3), back(4, water, 5), back(28, water, 5), back(28, high, 3));
    for (float px : { 4.0f, 28.0f }) {
      auto side = [&](float pz, float h, float pv) { return Vertex{ wx + px, g + h, z + pz + high, u + (px < 16 ? 3.5f : 28.5f), v + pv, 0, 1, 0, kMatObject, 0, u, v, u + 32, v + 16 }; };
      Quad(side(3, high, 3), side(3, water, 3), side(14, water, 14), side(14, high, 14));
    }
    EmitBox(wx + 2, wx + 30, z + high, z + 16 + high - 0.1f, g + 2, g + high - 0.1f, u + 2, v + 16, v + 16, v + 20);
    for (float px : { 4.0f, 24.0f })
      for (float pz : { 10.0f, 22.2f }) EmitBox(wx + px, wx + px + 4, z + pz - 3, z + pz, g, g + 4, u + px, v + 18, v + 18, v + 22);
  } else if (shape == kGate) {  // x, y: the lowest row; everything has its front in one plane
    const float top = v - 6 * kCell, g = std::max(GroundAt(wx + 16, wy + 7), GroundAt(wx + 80, wy + 7)), z = wy + kCell + g;
    for (float px : { 0.0f, 64.0f }) EmitBox(wx + px, wx + px + 32, z - 14, z, g, g + 32, u + px, top + 24, top + 24, top + 56);
    for (float px : { 0.0f, 67.0f }) EmitBox(wx + px, wx + px + 29, z - 16, z, g + 32, g + 39, u + px, top + 1, top + 17, top + 24);
    EmitBox(wx + 29, wx + 67, z - 15, z, g + 32, g + 41, u + 29, top, top + 15, top + 24);
  } else if (shape == kStatue) {  // x, y: its lowest row
    const float top = v - 40, g = GroundAt(wx + 16, wy + 4), z = wy + kCell + g;
    static const float kSide[][2] = { { 0, 32 }, { 8, 32 }, { 24, 18 }, { 33, 15 }, { 48, 0 } };  // row of the drawing, height
    auto at = [&](float px, float row, float h, float pv, float pu, float nx, float ny, float nz) { return Vertex{ wx + px, g + h, z + row - 48 + h, u + pu, top + pv, nx, ny, nz, kMatObject, 0, u, top, u + 32, top + 48 }; };
    for (int k = 0; k < 4; k++) {
      const float *a = kSide[k], *b = kSide[k + 1];
      const float fall = a[1] - b[1], deep = b[0] - a[0] - fall, len = std::sqrt(fall * fall + deep * deep), ny = std::max(deep, 0.0f) / len, nz = fall / len;
      Quad(at(0, a[0], a[1], a[0], 0, 0, ny, nz), at(0, b[0], b[1], b[0], 0, 0, ny, nz), at(32, b[0], b[1], b[0], 32, 0, ny, nz), at(32, a[0], a[1], a[0], 32, 0, ny, nz));
      if (k == 3) continue;
      for (int side = 0; side < 2; side++) {
        const float px = side * 32.0f, n = side * 2 - 1.0f, za = a[0] - 48 + a[1] + 16, zb = b[0] - 48 + b[1] + 16;
        auto edge = [&](float zz, float h) { return at(px, zz + 32 - h, h, 47.5f - h * 1.2f, side ? 31.5f - zz : zz + 0.5f, n, 0, 0); };
        Quad(edge(za, a[1]), edge(za, 0), edge(zb, 0), edge(zb, b[1]));
      }
    }
  } else if (shape == kTurret) {  // a round turret with a flat dome and a green ball, half in the wall behind it
    const float g = GroundAt(wx + 16, wy + 60), z = wy + 41.7f + g;
    style.u1 = u + 32, style.v1 = v + 56;
    EmitBox(wx, wx + 32, wy + 40 + g, wy + 56 + g, g, g + 6, u, v + 40, v + 50, v + 56);
    static const Ring kColumn[] = { { 12, 5.5f, 35.7f, 11.6f, 11.8f, false }, { 12, 9, 33.5f, 11.6f, 11, false }, { 11.2f, 10.5f, 33, 11, 9.8f, false }, { 11.2f, 27.5f, 28, 11, 0, false }, { 15.3f, 29.5f, 27.5f, 9, 0, false } };
    AppendRound(verts_, kColumn, 5, wx + 16, z, g, u + 16, v, style);
    static const Ring kDome[] = { { 15.3f, 29.5f, 11.5f, 14.6f, 15.5f, false }, { 15.3f, 32, 11, 14.6f, 12.8f, false }, { 12.6f, 35.2f, 11, 12, 10.8f, false }, { 8.5f, 37.5f, 11, 7.5f, 5, false }, { 5, 38.4f, 11, 5.8f, 1.6f, false } };
    AppendRound(verts_, kDome, 5, wx + 16, z, g, u + 16, v, style);
    static const Ring kJewel[] = { { 5, 38, 6, 4.9f, 4.8f, true }, { 5.2f, 40, 5.8f, 4.6f, 4.2f, true }, { 4, 42.6f, 5.4f, 3.4f, 3.2f, true }, { 2, 44, 4.8f, 1.7f, 1.7f, true }, { 0, 44.3f, 4.4f, 0, 0, true } };
    AppendRound(verts_, kJewel, 5, wx + 16, z, g, u + 16, v, style);
  } else if (shape == kTopiary) {
    style.v1 = v + 24;
    static const Ring kRings[] = { { 4, -0.5f, 18.5f, 3.5f, 2, false }, { 4, 3, 17, 3.5f, 1.5f, false }, { 6.6f, 5, 12.5f, 6.4f, 4.6f, false }, { 7.8f, 9, 9.5f, 7, 6.4f, false }, { 7, 13, 6.6f, 6.4f, 5.4f, false }, { 4.4f, 16.2f, 4.4f, 4.2f, 3.4f, false }, { 0, 17.5f, 2.6f, 0, 0, false } };
    round(kRings, 7, 8, 18, 0);
  } else if (shape == kCactus) {  // a thick barrel with a flower on top
    style.v1 = v + 24;
    static const Ring kRings[] = { { 5.8f, -0.5f, 19.8f, 5.6f, 3, false }, { 6.8f, 3, 17.5f, 6.6f, 3, false }, { 7.2f, 8, 12.8f, 6.8f, 3, false }, { 6.8f, 13, 8, 6.7f, 3, false }, { 6, 15.2f, 5, 6.4f, 4.2f, false },
      { 4, 16.8f, 4.8f, 4.2f, 3.2f, true }, { 0, 17.4f, 4.8f, 0, 0, true } };
    round(kRings, 7, 8, 16, 0);
  } else if (shape == kStoneHead) {
    const bool big = (from_[I(x, y)] % 512) > 30 && (from_[I(x, y)] % 512) < 42, tongue = from_[I(x, y)] % 512 > 50;
    const int wide = big ? 64 : 48, rows = big || tongue ? 64 : 56, mouth = big ? 56 : 48, left = x * 8 - (big ? 16 : 8), top = y * 8;
    const int ramp0 = big ? 20 : tongue ? 15 : 11, ramp1 = wide - ramp0;  // the ramp or tongue in front of the mouth
    const float tall = big ? 38 : 30, X = x0_ + left, g = GroundAt(X + wide / 2, wy + rows - 12);
    auto colour = [&](int px, int py) { return (int)paint_[(top + py) * w_ * 8 + left + px] & 15; };
    // Its outline: everything the bare ground around does not reach.
    const int black = colour(wide / 2, mouth - 4), speck = colour(1, big ? 38 : 0);
    std::vector<uint8_t> in(wide * rows, 1);
    std::vector<int> queue;
    auto leave = [&](int px, int py, bool start) {
      if (px < 0 || py < 0 || px >= wide || py >= rows || !in[py * wide + px]) return;
      const int c = colour(px, py);
      const bool outside = (py < 8 && (px < (big ? 16 : 8) || px >= wide - (big ? 16 : 8))) || (py >= mouth && px >= ramp0 && px < ramp1);
      if (!outside && c != sand_ && (c != speck || c == black)) return;
      in[py * wide + px] = 0, queue.push_back(py * wide + px);
    };
    for (int px = 0; px < wide; px++) leave(px, 0, true), leave(px, rows - 1, true);
    for (int py = 0; py < rows; py++) leave(0, py, true), leave(wide - 1, py, true);
    for (size_t q = 0; q < queue.size(); q++) {
      const int px = queue[q] % wide, py = queue[q] / wide;
      leave(px - 1, py, false), leave(px + 1, py, false), leave(px, py - 1, false), leave(px, py + 1, false);
    }
    HeadShape head{ wide, rows, ramp0, ramp1, tall, X, wy, g, (float)left, (float)top, kMatObject, in, std::vector<uint8_t>(wide * rows), std::vector<uint8_t>(wide * rows) };
    for (int k = 0; k < wide * rows; k++) {
      const int px = k % wide, py = k / wide;
      head.line[k] = colour(px, py) == black;
      head.hole[k] = py >= mouth - 9 && py < mouth && px > ramp0 + (big ? 2 : 1) && px < ramp1 - (big ? 3 : 2) && colour(px, py) == black;
    }
    AppendHead(verts_, head);
    // The inside of the mouth: black walls and floor.
    const float z = mouth, deep = 14, m0 = ramp0 + 1, m1 = ramp1 - 1, high0 = 12;
    const int bx = wide / 2, by = mouth - 4;
    auto dark = [&](float px, float pz, float h) { return Vertex{ X + px, g + h, wy + pz + g, left + bx + 0.5f, top + by + 0.5f, 0, 1, 0, kMatObject, 0, (float)left + bx, (float)top + by, left + bx + 1.0f, top + by + 1.0f }; };
    Quad(dark(m0, z - deep, high0), dark(m0, z - deep, 0.3f), dark(m1, z - deep, 0.3f), dark(m1, z - deep, high0));
    Quad(dark(m0, z - deep, 0.3f), dark(m0, z, 0.3f), dark(m1, z, 0.3f), dark(m1, z - deep, 0.3f));
    for (float px : { m0, m1 }) Quad(dark(px, z - deep, high0), dark(px, z - deep, 0.3f), dark(px, z - 0.3f, 0.3f), dark(px, z - 0.3f, high0));
    if (tongue) EmitBox(X + 16, X + 32, wy + g + 48, wy + g + 71, g, g + 2, left + 16, top + 48, top + 69, top + 71);
  } else if (shape == kTablet) {
    const float g = GroundAt(wx + 8, wy + 22), z = wy + 24 + g;
    EmitBox(wx + 0.5f, wx + 15.5f, z - 8, z, g, g + 16, u + 0.5f, v, v + 8, v + 24);
  } else if (shape == kSkeleton) {  // every drawn pixel of bone is a small block: arched ribs, a skull with horns, loose bones
    const int left = x * 8, top = y * 8;
    auto colour = [&](int px, int py) { return px < 0 || py < 0 || px > 31 || py > 31 ? -1 : (int)paint_[(top + py) * w_ * 8 + left + px]; };
    const int sand = colour(8, 0), shade = colour(12, 0), black = colour(8, 12), dark = colour(16, 1);
    auto high = [&](int px, int py, float *low) {  // 0: no bone here
      const int c = colour(px, py);
      *low = 0;
      if (c < 0 || c == sand || c == shade || (px < 8 && py >> 3 != 0 && py >> 3 != 2) || (px > 23 && py >> 3 != 1 && py >> 3 != 2)) return 0.0f;
      const float side = std::fabs(px + 0.5f - 16);
      if (py < 16) {
        if (side > 8) return c == black ? 0.0f : 1.8f;
        if (c == black || (c == dark && side > 1)) return 0.0f;  // between the ribs
        const float s = std::min(side / 8, 1.0f), h = 1 + 6 * std::sqrt(1 - s * s);
        *low = std::max(h - (side > 5 ? 2.5f : 1.2f), 0.0f);
        return h;
      }
      if (side > 5.5f) {
        const float h = 3.5f + (side - 5.5f) * 0.4f;
        *low = h - 2;
        return c == black ? 0.0f : h;
      }
      const float s = side / 6.5f, h = (py < 24 ? 5.5f : 5.5f - (py - 23) * 0.3f) * std::sqrt(1 - s * s) + 1;
      return c != black ? h : py > 20 && py < 24 && side < 4.2f ? h - 1.5f : 1.0f;
    };
    const float g = GroundAt(wx + 16, wy + 20);
    for (int py = 0; py < 32; py++) {
      for (int px = 0; px < 32; px++) {
        float low, other;
        const float h = high(px, py, &low);
        if (h == 0) continue;
        const float tu = u + px, tv = v + py, z = wy + py + g;
        auto at = [&](float dx, float dz, float up, float nx, float ny, float nz) { return Vertex{ wx + px + dx, g + up, z + dz, tu + 0.5f, tv + 0.5f, nx, ny, nz, kMatObject, 0, tu, tv, tu + 1, tv + 1 }; };
        Quad(at(0, 0, h, 0, 1, 0), at(0, 1, h, 0, 1, 0), at(1, 1, h, 0, 1, 0), at(1, 0, h, 0, 1, 0));
        // Its sides, where the next pixel does not hide them.
        auto open = [&](int qx, int qy) { const float next = high(qx, qy, &other); return next < h - 0.01f ? (next > low && other <= low ? next : low) : h; };
        float from = open(px, py + 1);
        if (from < h) Quad(at(0, 1, h, 0, 0.5f, 0.85f), at(0, 1, from, 0, 0.5f, 0.85f), at(1, 1, from, 0, 0.5f, 0.85f), at(1, 1, h, 0, 0.5f, 0.85f));
        from = open(px - 1, py);
        if (from < h) Quad(at(0, 0, h, -0.8f, 0.6f, 0), at(0, 0, from, -0.8f, 0.6f, 0), at(0, 1, from, -0.8f, 0.6f, 0), at(0, 1, h, -0.8f, 0.6f, 0));
        from = open(px + 1, py);
        if (from < h) Quad(at(1, 1, h, 0.8f, 0.6f, 0), at(1, 1, from, 0.8f, 0.6f, 0), at(1, 0, from, 0.8f, 0.6f, 0), at(1, 0, h, 0.8f, 0.6f, 0));
      }
    }
  } else if (shape == kHedge) {  // one round bush after the other, grown together
    int rows = 1;
    while (y + rows < h_ && rows < 16 && stone_[I(x, y + rows)] == kStonePart && attr_[I(x, y + rows)] == kHd2dAttr_Prop) rows++;
    const float wide = 23.5f, length = rows * kCell, kHigh = 10, g = GroundAt(wx + 12, wy + length + 2);
    auto high = [&](float px, float py) {
      const float turn = std::fabs(std::fmod(py + 8, 16.0f) - 8) / 8, waist = py < 8 || py > length - 8 ? 0 : 2.5f * std::pow(1 - turn, 2.0f);  // 0 where two bushes meet
      const float side = std::min(px, wide - px) - waist, back = py, f = std::max(0.0f, std::min(1.0f, std::min(side, back) / 6));
      return std::min(kHigh * std::sqrt(f * (2 - f)), std::max(length - py, 0.0f) * 1.0f);
    };
    static const float kX[] = { 0, 1.5f, 3, 5, 8, 11.75f, 15.5f, 18.5f, 20.5f, 22, 23.5f };
    for (float top = 0; top < length; top += 2) {
      for (int a = 0; a + 1 < 11; a++) {
        const float px[4] = { kX[a], kX[a], kX[a + 1], kX[a + 1] }, py[4] = { top, top + 2, top + 2, top };
        Vertex q[4];
        float most = 0;
        for (int k = 0; k < 4; k++) {
          const float h = high(px[k], py[k]), e = 0.5f;
          const float dx = (high(px[k] + e, py[k]) - high(px[k] - e, py[k])) / (2 * e), hu = high(px[k], py[k] - e), hd = high(px[k], py[k] + e), dz = std::max(2 * e + hd - hu, 0.05f), nz = (hu - hd) / dz;
          const float len = std::sqrt(dx * dx + 1 + nz * nz);
          most = std::max(most, h);
          q[k] = { wx + px[k], g + h, wy + py[k] + g + h, u + px[k], v + py[k], -dx / len, 1 / len, nz / len, kMatObject, 0, u, v, u + 24, v + length };
        }
        if (most > 0) Quad(q[0], q[1], q[2], q[3]);
      }
    }
  } else if (shape == kPlinth) {
    int rows = 1;
    while (y + rows < h_ && rows < 6 && stone_[I(x, y + rows)] == kStonePart && attr_[I(x, y + rows)] == kHd2dAttr_Prop) rows++;
    const float g = GroundAt(wx + 8, wy + rows * kCell + 2), z = wy + rows * kCell + g;
    EmitBox(wx, wx + 16, wy + g, z, g, g + 6, u, v - 4, v + rows * kCell - 6, v + rows * kCell);
  } else if (shape == kBall) {
    const float g = GroundAt(wx + 8, wy + 12), z = wy + 16 + g;
    EmitBox(wx + 1, wx + 15, z - 11, z, g, g + 5, u + 1, v, v + 11, v + 16);
    static const Ring kRings[] = { { 3.6f, 4.6f, 9.6f, 3.2f, 0, false }, { 5.2f, 6.2f, 8.6f, 4.3f, 0, false }, { 5.9f, 8.6f, 6.6f, 4.6f, 0, false }, { 5.2f, 11, 4.6f, 4.2f, 0, false }, { 3.4f, 12.8f, 3.2f, 2.8f, 0, false }, { 0, 13.6f, 2.6f, 0, 0, false } };
    round(kRings, 6, 8, 10.5f, 0);
  } else if (shape == kBushShape) {
    float g = std::max(GroundAt(wx + 8, wy + 8), GroundAt(wx + 8, wy + 15));
    AppendBush(verts_, wx + 8, wy + 8 + g, g, u, v, kMatGround);
  } else if (shape == kSkull) {
    float g = GroundAt(wx + 8, wy + 14), z = wy + 14.5f + g;
    EmitBox(wx + 0.5f, wx + 15.5f, z - 10, z, g, g + 11, u + 0.5f, v + 2, v + 4, v + 15);
    EmitBox(wx + 1.5f, wx + 14.5f, z - 9, z - 1.5f, g + 11, g + 20.5f, u + 1.5f, v - 7.5f, v - 6.5f, v + 3.5f);
  } else if (shape == kPost || shape == kPostWithRail) {
    static const Ring kRings[] = { { 3.7f, -2, 14.9f, 3.9f, 0, false }, { 3.7f, 7.6f, 8.1f, 3.9f, 0, false }, { 3.7f, 7.6f, 4, 3.9f, 3.9f, true }, { 0, 7.6f, 4, 0, 0, true } };
    style.u1 = u + 8;
    round(kRings, 4, 4, 11, 0);
    if (shape == kPostWithRail) {  // it leads to the next post in front of this one
      float back = GroundAt(wx + 4, wy + 11), front = GroundAt(wx + 4, wy + 27), g = std::max(back, front);
      EmitBox(wx + 2.8f, wx + 5.2f, wy + 14 + back, wy + 24 + front, g + 3, g + 6.4f, u + 2.8f, v + 8.5f, v + 14, v + 15);
    }
  } else if (shape == kPeg && paint_[(y * 8 + 8) * w_ * 8 + x * 8 + 2] == paint_[(y * 8 + 8) * w_ * 8 + x * 8]) {  // the slender ones of the dark world, with a light cap
    static const Ring kRings[] = { { 3.7f, -1, 12.6f, 3.6f, 0, false }, { 3.7f, 8, 6.4f, 3.6f, 0, false }, { 3.7f, 8, 5.6f, 3.2f, 0, false }, { 3.3f, 9.4f, 3.6f, 3, 1.9f, true }, { 2, 10.5f, 3.6f, 1.9f, 1.3f, true }, { 0, 10.9f, 3.6f, 0, 0, true } };
    style.u0 = u + 4, style.u1 = u + 12;
    round(kRings, 6, 8, 10, 0);
  } else if (shape == kPeg) {  // a thick one for the hammer
    static const Ring kRings[] = { { 5.8f, -1, 14.4f, 5.8f, 0, false }, { 5.8f, 4, 10.4f, 5.8f, 0, false }, { 6.7f, 4.2f, 9.8f, 6.7f, 0, false }, { 6.7f, 6, 8.4f, 6.7f, 0, false },
      { 6.7f, 6, 4.6f, 6.7f, 4.5f, true }, { 0, 6, 4.6f, 0, 0, true } };
    round(kRings, 6, 8, 9, 0);
  } else if (shape == kMooring) {
    static const Ring kRings[] = { { 6.7f, -1, 17.6f, 6.4f, 0, false }, { 7, 4, 14.4f, 6.7f, 0, false }, { 7, 8.4f, 11.6f, 6.7f, 0, false }, { 6.6f, 9.4f, 6, 6.4f, 5.3f, true }, { 5.2f, 9.4f, 6, 5.2f, 4.1f, true }, { 4.9f, 8.2f, 6, 4.8f, 3.8f, true }, { 0, 8.2f, 6, 0, 0, true } };
    style.v1 = v + 24;
    round(kRings, 7, 7.5f, 11.5f, 0);
  } else if (shape == kSign) {
    const float g = std::max(GroundAt(wx + 8, wy + 8), GroundAt(wx + 8, wy + 15));
    AppendSign(verts_, wx, wy + 14 + g, g, u, v, kMatObject);
  } else if (shape == kGrave) {  // it stands: a step, two posts and the arched stone between them
    const float g = GroundAt(wx + 16, wy + 24), foot = wy + 29 + g;
    auto at = [&](float px, float h, float z, float tu, float tv, float nx, float ny, float nz) {
      return Vertex{ wx + px, g + h, z, u + tu, v + tv, nx, ny, nz, kMatObject, 0, u, v, u + 32, v + 32 };
    };
    // A block of drawing rows: its front stands upright at z, a row for each pixel of height.
    auto box = [&](float x1, float x2, float zb, float zf, float low, float high, float tu, float tw) {
      const float t0 = 30 - high, t1 = 30 - low;
      Quad(at(x1, high, zf, tu, t0, 0, 0, 1), at(x1, low, zf, tu, t1, 0, 0, 1), at(x2, low, zf, tw, t1, 0, 0, 1), at(x2, high, zf, tw, t0, 0, 0, 1));
      Quad(at(x2, high, zb, tw, t0, 0, 0, -1), at(x2, low, zb, tw, t1, 0, 0, -1), at(x1, low, zb, tu, t1, 0, 0, -1), at(x1, high, zb, tu, t0, 0, 0, -1));
      Quad(at(x1, high, zb, tu, t0, 0, 1, 0), at(x1, high, zf, tu, t0 + 2, 0, 1, 0), at(x2, high, zf, tw, t0 + 2, 0, 1, 0), at(x2, high, zb, tw, t0, 0, 1, 0));
      Quad(at(x1, high, zb, 1, 8, -1, 0, 0), at(x1, low, zb, 1, 20, -1, 0, 0), at(x1, low, zf, 4, 20, -1, 0, 0), at(x1, high, zf, 4, 8, -1, 0, 0));
      Quad(at(x2, high, zf, 28, 8, 1, 0, 0), at(x2, low, zf, 28, 20, 1, 0, 0), at(x2, low, zb, 31, 20, 1, 0, 0), at(x2, high, zb, 31, 8, 1, 0, 0));
    };
    box(0, 32, foot - 14, foot, -1, 7, 0, 32);
    box(0, 4.5f, foot - 11, foot - 2.5f, 7, 15, 0, 4.5f);
    box(27.5f, 32, foot - 11, foot - 2.5f, 7, 15, 27.5f, 32);
    const float left = 4.5f, right = 27.5f, front = foot - 4.5f, back = foot - 10;
    auto crown = [&](float px) { const float t = (px - 16) / 12.2f; return 20 + 14 * std::sqrt(std::max(1 - t * t, 0.0f)); };
    auto row = [](float h) { return std::max(30 - h * 0.86f, 0.6f); };  // the drawing, a little stretched
    for (float a = left; a < right - 0.5f; a += 1) {
      const float b = std::min(a + 1, right), ha = crown(a), hb = crown(b), slope = (hb - ha) / (b - a), len = std::sqrt(1 + slope * slope);
      const float nx = -slope / len, ny = 1 / len;
      Quad(at(a, ha, front, a, row(ha), 0, 0, 1), at(a, 7, front, a, 23, 0, 0, 1), at(b, 7, front, b, 23, 0, 0, 1), at(b, hb, front, b, row(hb), 0, 0, 1));
      Quad(at(b, hb, back, b, 3, 0, 0, -1), at(b, 7, back, b, 8, 0, 0, -1), at(a, 7, back, a, 8, 0, 0, -1), at(a, ha, back, a, 3, 0, 0, -1));
      Quad(at(a, ha, back, a, 2, nx, ny, 0), at(a, ha, front, a, 4, nx, ny, 0), at(b, hb, front, b, 4, nx, ny, 0), at(b, hb, back, b, 2, nx, ny, 0));
    }
  } else if (shape == kMailbox) {  // a box under a rounded roof on a post; u, v: the upper left of its drawing
    const float g = GroundAt(wx + 8, wy + 20), foot = wy + 20 + g;
    auto at = [&](float px, float h, float pz, float tu, float tv, float nx, float ny, float nz) {
      return Vertex{ wx + px, g + h, foot + pz, u + tu, v + tv, nx, ny, nz, kMatObject, 0, u, v, u + 16, v + 24 };
    };
    // The post, the wood of its drawing all around.
    EmitBox(wx + 6, wx + 10, foot - 2, foot + 1.5f, g - 1, g + 6, u + 6, v + 16.5f, v + 16.5f, v + 21);
    const float left = 1.5f, right = 14.5f, back = -6, front = 3, low = 5.5f, high = 11.5f;
    auto face = [&](float pz, float t0, float t1, float nz) { Quad(at(left, high, pz, left, t0, 0, 0, nz), at(left, low, pz, left, t1, 0, 0, nz), at(right, low, pz, right, t1, 0, 0, nz), at(right, high, pz, right, t0, 0, 0, nz)); };
    face(front, 10.2f, 15.6f, 1), face(back, 14, 15.6f, -1);  // the front with its slot
    for (int side = -1; side <= 1; side += 2) {
      const float px = side < 0 ? left : right;
      Quad(at(px, high, back, 2, 14, side, 0, 0), at(px, low, back, 2, 15.6f, side, 0, 0), at(px, low, front, 11, 15.6f, side, 0, 0), at(px, high, front, 11, 14, side, 0, 0));
    }
    Quad(at(left, low, front, 3, 15.5f, 0, -1, 0), at(left, low, back, 3, 15.5f, 0, -1, 0), at(right, low, back, 3, 15.5f, 0, -1, 0), at(right, low, front, 3, 15.5f, 0, -1, 0));
    // The roof, a red vault from the front to the back that sticks out a little all around.
    const int kSteps = 10;
    const float cx = 8, rx = 7.3f, ry = 5, eave = high - 0.3f, f = front + 1, b = back - 1;
    for (int k = 0; k < kSteps; k++) {
      const float a0 = kPi - kPi * k / kSteps, a1 = kPi - kPi * (k + 1) / kSteps;
      const float x0 = cx + rx * std::cos(a0), h0 = eave + ry * std::sin(a0), x1 = cx + rx * std::cos(a1), h1 = eave + ry * std::sin(a1);
      const float n0x = std::cos(a0), n0y = std::sin(a0), n1x = std::cos(a1), n1y = std::sin(a1);
      Quad(at(x0, h0, b, x0, 1.5f, n0x, n0y, 0), at(x0, h0, f, x0, 8.5f, n0x, n0y, 0), at(x1, h1, f, x1, 8.5f, n1x, n1y, 0), at(x1, h1, b, x1, 1.5f, n1x, n1y, 0));
      // its rim in front, light wood, and the dark gable behind the rim
      Quad(at(x0, h0, f, x0, 9.5f, 0, 0, 1), at(x0, eave + (h0 - eave) * 0.78f, f, x0, 9.5f, 0, 0, 1), at(x1, eave + (h1 - eave) * 0.78f, f, x1, 9.5f, 0, 0, 1), at(x1, h1, f, x1, 9.5f, 0, 0, 1));
      for (float pz : { front, back }) {
        const float nz = pz > 0 ? 1 : -1;
        Quad(at(x0, h0, pz, x0, 7.5f, 0, 0, nz), at(x0, high, pz, x0, 8, 0, 0, nz), at(x1, high, pz, x1, 8, 0, 0, nz), at(x1, h1, pz, x1, 7.5f, 0, 0, nz));
      }
    }
  } else if (shape == kRail) {
    float g = GroundAt(wx + 4, wy + 11), z = wy + 11 + g;
    EmitBox(wx - 1, wx + 9, z - 1.2f, z + 1.2f, g + 3, g + 6.4f, u - 1, v + 3, v + 4, v + 7);
  } else if (shape == kPot) {
    static const Ring kRings[] = {
      { 4.6f, -1, 14.9f, 4.6f, 0, false }, { 6.4f, 2.2f, 12.6f, 6, 0, false }, { 7.2f, 5, 10.8f, 6.9f, 0, false }, { 6, 7.6f, 9.2f, 5.8f, 0, false },
      { 4, 8.8f, 8.2f, 3.8f, 0, false }, { 4.6f, 10.4f, 7.2f, 4, 0, false }, { 4.6f, 10.4f, 4, 4, 3.9f, true }, { 2.9f, 10.4f, 4, 2.6f, 2.2f, true }, { 2.6f, 6, 4, 0.5f, 0.5f, true }, { 0, 6, 4, 0, 0, true } };
    round(kRings, 10, 8, 9.5f, 0);
  } else if (shape == kTable) {
    float g = GroundAt(wx + 16, wy + 12);  // a plank on four short legs
    EmitBox(wx + 1, wx + 31, wy + 5 + g, wy + 16 + g, g + 2.6f, g + 5, u + 1, v + 1, v + 11.5f, v + 13.5f);
    for (int k = 0; k < 4; k++) {
      const float px = k & 1 ? 26.5f : 2.5f, z = wy + g + (k & 2 ? 15.5f : 8.5f);
      EmitBox(wx + px, wx + px + 3, z - 2.5f, z, g - 0.5f, g + 2.6f, u + px, v + 13, v + 13, v + 15);
    }
  } else if (shape == kWell) {  // a collar of stone around a dark shaft
    const float g = GroundAt(wx + 16, wy + 20), high = 5, z0 = wy + g;
    auto at = [&](float px, float h, float pz, float tu, float tv, float nx, float ny, float nz) {
      return Vertex{ wx + px, g + h, z0 + pz, u + tu, v + tv, nx, ny, nz, kMatObject, 0, u, v, u + 32, v + 32 };
    };
    // A piece of the collar's upper side, as it is drawn.
    auto top = [&](float x1, float t0, float x2, float t1) {
      Quad(at(x1, high, t0 + high, x1, t0, 0, 1, 0), at(x1, high, t1 + high, x1, t1, 0, 1, 0), at(x2, high, t1 + high, x2, t1, 0, 1, 0), at(x2, high, t0 + high, x2, t0, 0, 1, 0));
    };
    const float l = 2, r = 30, back = 1, front = 26, il = 8, ir = 24, ib = 8, ig = 22;
    top(5, back, 27, 3), top(l, 3, r, ib), top(l, ib, il, ig), top(ir, ib, r, ig), top(l, ig, r, front);
    // Its front and sides.
    Quad(at(l, high, front + high, l, 26, 0, 0, 1), at(l, 0, front + high, l, 30.5f, 0, 0, 1), at(r, 0, front + high, r, 30.5f, 0, 0, 1), at(r, high, front + high, r, 26, 0, 0, 1));
    for (int side = -1; side <= 1; side += 2) {
      const float px = side < 0 ? l : r, tu = side < 0 ? 3 : 29;
      Quad(at(px, high, 3 + high, tu - 1, 9, side, 0, 0), at(px, 0, 3 + high, tu - 1, 20, side, 0, 0), at(px, 0, front + high, tu + 1, 20, side, 0, 0), at(px, high, front + high, tu + 1, 9, side, 0, 0));
    }
    // The shaft: its floor, the wall at the back and the two beside it.
    Quad(at(il, 0.3f, ib + high, 15, 15, 0, 1, 0), at(il, 0.3f, ig + high, 15, 16, 0, 1, 0), at(ir, 0.3f, ig + high, 16, 16, 0, 1, 0), at(ir, 0.3f, ib + high, 16, 15, 0, 1, 0));
    Quad(at(il, high, ib + high, il, 5.5f, 0, -1, 0), at(il, 0, ib + high, il, 8.5f, 0, -1, 0), at(ir, 0, ib + high, ir, 8.5f, 0, -1, 0), at(ir, high, ib + high, ir, 5.5f, 0, -1, 0));
    for (int side = -1; side <= 1; side += 2) {
      const float px = side < 0 ? il : ir, tu = side < 0 ? 7 : 25;
      Quad(at(px, high, ib + high, tu, 10, -side, 0, 0), at(px, 0, ib + high, tu, 12, -side, 0, 0), at(px, 0, ig + high, tu, 20, -side, 0, 0), at(px, high, ig + high, tu, 18, -side, 0, 0));
    }
  } else if (shape == kLittleTree || shape == kDarkLittleTree) {
    style.u1 = u + 32, style.v1 = v + 32;
    style.lean = -1;  // the lawn between the roots and around the crown is cut out
    static const Ring kTrunk[] = { { 15, -0.5f, 18.4f, 14.4f, 10.6f, false }, { 12.6f, 2, 17.4f, 13.8f, 9, false }, { 10, 6.5f, 16.5f, 12.6f, 7, false } };
    static const Ring kDarkTrunk[] = { { 15, -0.5f, 26, 14, 4.4f, false }, { 12.6f, 2, 24.6f, 13.4f, 3, false }, { 10, 6.5f, 23.4f, 11, 1.2f, false } };
    round(shape == kDarkLittleTree ? kDarkTrunk : kTrunk, 3, 16, 17, 0, 0.26f);
    static const Ring kCrown[] = { { 9, 5.2f, 24, 1, 0, true }, { 13.4f, 4.6f, 24, 2, 0, true }, { 13.4f, 4.6f, 11, 13.6f, 12.7f, true }, { 14.3f, 6.2f, 11, 12.2f, 11.3f, true },
      { 13.5f, 8.6f, 10.9f, 10.8f, 10, true }, { 10.6f, 10.9f, 10.6f, 8.2f, 7.6f, true }, { 5.6f, 12.4f, 10.2f, 4.2f, 3.9f, true }, { 0, 12.9f, 10, 0, 0, true } };
    round(kCrown, 8, 16, 17, 0, 0.05f);
  } else if (shape == kStonePile) {
    const size_t first = verts_.size();
    // Four stones and one on top of them. Only that one is drawn completely, so all of them look like it.
    const float g = std::max(GroundAt(wx + 16, wy + 8), GroundAt(wx + 16, wy + 31));
    for (int k = 0; k < 4; k++)
      AppendStone(verts_, 2, wx + (k & 1) * 16, wy + (k >> 1) * 16, u + 8, v + 8, kMatObject, g, [&](float px, float py) { return GroundAt(px, py); });
    const float high = kSmallStone.height - 1;  // it sinks into the gap between them
    AppendStone(verts_, 2, wx + 8, wy + 9 - high, u + 8, v + 8, kMatObject, g + high, [&](float, float) { return g + high; });
    // Its outline touches the stones drawn around it. Stay a little inside.
    for (size_t k = first; k < verts_.size(); k++) verts_[k].u += (u + 16 - verts_[k].u) * 0.1f, verts_[k].v += (v + 16.5f - verts_[k].v) * 0.1f;
  } else if (shape == kRockPile) {
    style.u1 = u + 32, style.v1 = v + 32, style.lean = -1;
    // Steps with eight straight sides, as in the drawing, and a flat top.
    static const Ring kRings[] = { { 15.6f, -0.5f, 22, 16, 9.2f, false }, { 15.2f, 3.6f, 16.9f, 15.7f, 12, false }, { 12.6f, 3.9f, 16.5f, 15, 9.2f, false }, { 12.2f, 7.5f, 11.7f, 14, 11.1f, false },
      { 9.8f, 7.8f, 14, 13.4f, 6.5f, false }, { 9.4f, 11.2f, 4.5f, 12, 12.9f, false }, { 7, 11.5f, 5.5f, 8, 9.2f, false }, { 6.2f, 15, 3.5f, 5.4f, 6.5f, false }, { 6.2f, 15, 4.8f, 5.2f, 4.8f, true }, { 0, 15, 4.8f, 0, 0, true } };
    round(kRings, 10, 16, 17, 0, 0, true);
  } else if (shape == kVane || shape == kVaneWithBird) {
    static const Ring kRings[] = {
      { 1.8f, 0, 17, 2, 0, false }, { 1.8f, 10, 8, 2, 0, false }, { 2.9f, 11, 7, 2.8f, 0, false }, { 3.1f, 13, 4.9f, 2.9f, 0, false }, { 2, 15, 3, 1.6f, 0, false }, { 0, 15.8f, 2.5f, 0, 0, false } };
    bool bird = shape == kVaneWithBird;
    // The pole stands on the base, which is one cell high: 8 pixels further south than drawn.
    float px = bird ? 16 : 8, py = bird ? 16 + 17.5f : 17.5f;
    float g = GroundAt(wx + px, wy + py) + kCell, z = wy + py + g, dv = bird ? 16 : 0;
    style.u0 = u + px - 3, style.u1 = u + px + 3, style.v1 = v + dv + 18;
    AppendRound(verts_, kRings, bird ? 2 : 6, wx + px, z, g, u + px, v + dv, style);
    if (bird) {
      auto at = [&](float cx, float cy) { return Vertex{ wx + cx, g + 10 + (24 - cy) / 0.92f, z, u + cx, v + cy, 0, 0.6f, 0.8f, kMatObject, -1, u, v, u + 32, v + 24 }; };
      Quad(at(0, 0), at(0, 24), at(32, 24), at(32, 0));
    }
  }
}

// The hedges around the Palace of Darkness: grass on top, roots at the front and at the sides, 14 pixels high.
void Terrain::FindMaze(const Hd2dScene &s) {
  maze_.assign(w_ * h_, 0), maze_front_ = -1;
  if (!s.dark_world) return;
  auto place = [&](int i) { return from_[i] >= 0 && from_[i] % 512 >= 384 && from_[i] / 512 >= 192 && from_[i] / 512 < 320; };
  auto colours = [&](int i) { return s.words[i] >> 10 & 7; };
  auto tile = [&](int i) { return s.words[i] & 0x3ff; };
  for (int i = 0; i < w_ * h_; i++) {
    const int t = tile(i);
    if (!place(i) || attr_[i] == kHd2dAttr_Prop || colours(i) != 5) continue;
    if ((t >= 0x140 && t <= 0x145) || (t >= 0x150 && t <= 0x154) || t == 0x12e || t == 0x162 || t == 0x172 || t == 0x126 || t == 0x136 || t == 0x12d || t == 0x12c || t == 0x13c ||
        (t >= 0x116 && t <= 0x118) || t == 0x125 || t == 0x14c || t == 0x15d || t == 0x16d || t == 0x17c) maze_[i] = 1;
  }
  int plain = -1;
  std::vector<int> uses(1024, 0);
  for (int i = 0; i < w_ * h_; i++)
    if (place(i) && attr_[i] == 0 && colours(i) != 5 && ++uses[tile(i)] && (plain < 0 || uses[tile(i)] > uses[tile(plain)])) plain = i;
  for (int i = 0; i + 2 * w_ < w_ * h_; i++) {
    if (maze_[i] != 1) continue;
    raised_[i] = 1, stone_[i] = kStonePart, plain_[i] = plain;
    if (maze_[i + w_] == 1) continue;
    for (int k = 1; k < 3; k++) {
      const int c = i + k * w_, t = tile(c);
      if (maze_[c] == 1) break;
      if (!((t >= 0x100 && t <= 0x111) && colours(c) == 7)) break;  // a way leads through below it
      maze_[c] = 2, raised_[c] = 1, stone_[c] = kStonePart, plain_[c] = plain;
      if (k == 1 && t == 0x100 && maze_front_ < 0 && tile(c + 1) == 0x101) maze_front_ = c;
    }
  }
}

void Terrain::EmitMaze(int x, int y) {
  const int i = I(x, y);
  if (maze_[i] != 1) return;
  const float high = 14, wx = x0_ + x * kCell, wy = y0_ + y * kCell, u = x * kCell, v = y * kCell;
  const float g = maze_front_ < 0 ? GroundAt(wx + 4, wy + 4) : GroundAt(x0_ + maze_front_ % w_ * kCell + 4, y0_ + maze_front_ / w_ * kCell + 4);
  auto at = [&](float px, float h, float pz, float tu, float tv, float nx, float ny, float nz) { return Vertex{ wx + px, g + h, wy + pz + g, tu, tv, nx, ny, nz, kMatObject, 0, 0, 0, 0, 0 }; };
  auto put = [&](Vertex a, Vertex b, Vertex c, Vertex d, float u0, float v0, float u1, float v1) {
    for (Vertex *q : { &a, &b, &c, &d }) q->u0 = u0, q->v0 = v0, q->u1 = u1, q->v1 = v1;
    Quad(a, b, c, d);
  };
  put(at(0, high, high, u, v, 0, 1, 0), at(0, high, 8 + high, u, v + 8, 0, 1, 0), at(8, high, 8 + high, u + 8, v + 8, 0, 1, 0), at(8, high, high, u + 8, v, 0, 1, 0), u, v, u + 8, v + 8);
  if (plain_[i] >= 0) {  // earth right below the leaves: nobody shall be seen through the gaps between them
    const float pu = plain_[i] % w_ * kCell, pv = plain_[i] / w_ * kCell, in = high - 0.6f;
    put(at(0, in, in, pu, pv, 0, 1, 0), at(0, in, 8 + in, pu, pv + 8, 0, 1, 0), at(8, in, 8 + in, pu + 8, pv + 8, 0, 1, 0), at(8, in, in, pu + 8, pv, 0, 1, 0), pu, pv, pu + 8, pv + 8);
  }
  const int below = i + w_;
  if (maze_[below] != 1) {  // the front; where a way leads through only its upper edge
    const bool open = maze_[below] != 2;
    const float tv = v + 8, low = open ? 11 : 0;
    put(at(0, high, 8 + high, u, tv, 0, 0, 1), at(0, low, 8 + high, u, tv + high - low, 0, 0, 1), at(8, low, 8 + high, u + 8, tv + high - low, 0, 0, 1), at(8, high, 8 + high, u + 8, tv, 0, 0, 1), u, tv, u + 8, tv + high - low);
  }
  if (maze_front_ < 0) return;
  for (int side = -1; side <= 1; side += 2) {
    if (x + side < 0 || x + side >= w_ || maze_[i + side] == 1) continue;
    const float px = side < 0 ? 0 : 8, tu = (maze_front_ % w_ + (y & 1)) * kCell, tv = maze_front_ / w_ * kCell;
    put(at(px, high, high, tu, tv, side, 0, 0), at(px, 0, high, tu, tv + high, side, 0, 0), at(px, 0, 8 + high, tu + 8, tv + high, side, 0, 0), at(px, high, 8 + high, tu + 8, tv, side, 0, 0), tu, tv, tu + 8, tv + high);
  }
}

// All big trees are the same one in different colours. In a forest they cover each other, so
// a complete one for each set of colours goes below the map in the texture. The small trees
// of the Lost Woods stand in thickets of two kinds and are treated alike, and so are the stumps.
void Terrain::FindBigTrees(const Hd2dScene &s) {
  static const uint16_t kNone = 0xffff;
  static const uint16_t kDrawing[10][4] = {  // the left half, the right one is mirrored
    { kNone, 0x03c, 0x03d, 0x03e }, { 0x00e, 0x000, 0x001, 0x002 }, { 0x00f, 0x010, 0x011, 0x012 }, { 0x01f, 0x020, 0x021, 0x022 }, { 0x02f, 0x030, 0x031, 0x032 },
    { 0x03f, 0x003, 0x004, 0x005 }, { 0x01d, 0x008, 0x009, 0x00a }, { 0x01e, 0x018, 0x019, 0x01a }, { kNone, 0x028, 0x029, 0x02a }, { kNone, kNone, 0x00d, 0x02d } };
  // Other cells such a tree is drawn with, where the forest around it is dark.
  static const uint16_t kOthers[] = { 0x105, 0x106, 0x108, 0x126, 0x129, 0x142, 0x143, 0x144, 0x145, 0x146, 0x147, 0x155, 0x15a, 0x15b, 0x168, 0x169, 0x16a, 0x16b, 0x178, 0x179, 0x17a, 0x17b };
  static const uint16_t kSmall[4][2] = { { 0x106, 0x144 }, { 0x116, 0x14b }, { 0x126, 0x163 }, { 0x136, 0x137 } };
  static const uint16_t kSmallOthers[] = { 0x109, 0x118, 0x119, 0x142, 0x143, 0x152, 0x162, 0x171 };
  static const uint16_t kStumps[4][2] = { { 0x0cb, 0x0cc }, { 0x0db, 0x0dc }, { 0x0eb, 0x0ec }, { 0x0fb, 0x0fc } };
  static const uint16_t kHollow[6][2] = { { 0x12c, 0x12d }, { 0x122, 0x140 }, { 0x132, 0x141 }, { 0x14e, 0x128 }, { 0x15e, 0x0fe }, { 0x17c, 0x17f } };
  auto drawing = [&](int kind) { return kind == kWoodTree ? kSmall : kind == kStump ? kStumps : kHollow; };
  auto rows = [](int kind) { return kind == kHollowStump ? 6 : 4; };
  const int kKindKey = 1 << 16;
  trees_.clear(), tree_cells_.clear(), spare_.clear();
  const int across = w_ / 8;
  std::vector<int> looks;  // look and palette of each spare tree
  std::vector<int> root_colours;  // the palette of its roots, which may be another one
  auto entry = [&](int key) {
    const size_t which = std::find(looks.begin(), looks.end(), key) - looks.begin();
    if (which == looks.size()) looks.push_back(key), root_colours.push_back(-1);
    return which;
  };
  std::vector<uint8_t> mine(w_ * h_, 0);
  std::vector<std::pair<int, int>> found;
  for (int y = 0; y < h_; y++) {
    for (int x = 0; x + 1 < w_; x++) {
      const int word = s.words[I(x, y)], tile = word & 0x3ff, colours = word >> 10 & 7;
      // The narrow ones, found by the right one of the two cells left of their middle.
      const int kind = tile == 0x14b && !s.dark_world && InWoods(I(x, y)) ? kWoodTree : tile == 0x0dc ? kStump : tile == 0x140 && InWoods(I(x, y)) ? kHollowStump : kBigTree;
      if (kind != kBigTree) {
        const uint16_t (*lines)[2] = drawing(kind);
        if ((word & 0xc000) || s.words[I(x + 1, y)] != (word | 0x4000) || x < 1 || y < 1 || x + 2 >= w_ || y - 1 + rows(kind) > h_ || (s.words[I(x, y + 1)] & 0x3ff) != lines[2][1]) continue;
        const size_t which = entry(s.look[I(x, y)] * 8 + colours + kind * kKindKey);
        trees_.push_back({ x - 1, y - 1, (int)which % across * 8, h_ + (int)which / across * 10, (TreeKind)kind });
        for (int c = 0; c < 4 * rows(kind); c++) {
          const int cell = I(x - 1 + c % 4, y - 1 + c / 4), t = s.words[cell] & 0x3ff;
          bool part = kind == kWoodTree && std::find(std::begin(kSmallOthers), std::end(kSmallOthers), t) != std::end(kSmallOthers);
          for (int k = 0; k < rows(kind); k++) part |= t == lines[k][0] || t == lines[k][1];
          if (part && !mine[cell]) mine[cell] = 1, tree_cells_.push_back(cell);
        }
        continue;
      }
      // The hollow tree of the lumberjacks once it can be opened, found by the edge of its hole.
      if (tile == 0x160 && !(word & 0xc000) && x >= 2 && y >= 5 && x + 5 < w_ && y + 4 < h_ && (s.words[I(x + 1, y)] & 0x3ff) == 0x1ee && (s.words[I(x + 1, y + 2)] & 0x3ff) == 0x10b) {
        const size_t which = entry(s.look[I(x, y)] * 8 + colours);
        trees_.push_back({ x - 2, y - 5, (int)which % across * 8, h_ + (int)which / across * 10, kOpenTree });
        for (int cy = y - 2; cy <= y + 4; cy++)
          for (int cx = x - 2; cx < x + 6; cx++)
            if (const int c = I(cx, cy), own = s.words[c] & 0x3ff; !mine[c] && own != 0x0aa) mine[c] = 1, tree_cells_.push_back(c);
        continue;
      }
      const int row = tile == 0x012 ? 2 : tile == 0x022 ? 3 : tile == 0x032 ? 4 : tile == 0x005 ? 5 : -1;
      if (row < 0 || (word & 0xe000) != 0x2000 || s.words[I(x + 1, y)] != (word | 0x4000)) continue;
      const std::pair<int, int> at(x - 3, y - row);      bool known = false;
      for (size_t k = found.size(); k-- > 0 && !known;) known = found[k] == at;
      if (known) continue;
      found.push_back(at);
      const size_t which = entry(s.look[I(x, y)] * 8 + colours);
      trees_.push_back({ at.first, at.second, (int)which % across * 8, h_ + (int)which / across * 10, kBigTree });
      int roots = colours;
      for (int cx = std::max(at.first + 1, 0); cx < std::min(at.first + 7, w_) && at.second + 7 < h_; cx++) {
        const int c = s.words[I(cx, at.second + 7)];
        if ((c & 0x3ff) >= 0x018 && (c & 0x3ff) <= 0x01a) roots = root_colours[which] = c >> 10 & 7;
      }
      for (int cy = std::max(at.second, 0); cy < std::min(at.second + 10, h_); cy++) {
        for (int cx = std::max(at.first, 0); cx < std::min(at.first + 8, w_); cx++) {
          const int c = I(cx, cy), t = s.words[c] & 0x3ff;
          const int own = s.words[c] >> 10 & 7;
          if (mine[c] || (own != colours && (own != roots || cy < at.second + 6 || t >= 0x040))) continue;
          const bool rim = s.dark_world && cy == at.second && (t == 0x112 || t == 0x113);  // grass with the upper rim of the crown
          if (t < 0x040 || rim || std::find(std::begin(kOthers), std::end(kOthers), t) != std::end(kOthers)) mine[c] = 1, tree_cells_.push_back(c);
        }
      }
    }
  }
  if (looks.empty()) return;
  spare_.assign(((looks.size() - 1) / across + 1) * 10 * w_, SpareCell{ 0, 0, SpareCell::kEmpty });
  for (size_t k = 0; k < looks.size(); k++) {
    for (int c = 0; c < 80; c++) {
      const int x = c % 8, y = c / 8;
      const int kind = looks[k] / kKindKey, key = looks[k] % kKindKey, half = kind == kBigTree ? 4 : 2;
      if (kind != kBigTree && (x >= 4 || y >= rows(kind))) continue;
      const uint16_t tile = kind == kBigTree ? kDrawing[y][x < 4 ? x : 7 - x] : drawing(kind)[y][x < 2 ? x : 3 - x];
      if (tile == kNone) continue;
      const bool root = kind == kBigTree && root_colours[k] >= 0 && (y >= 7 || tile == 0x01d);
      spare_[((k / across) * 10 + y) * w_ + (k % across) * 8 + x] = { (uint16_t)(tile | (root ? root_colours[k] : key & 7) << 10 | (x < half ? 0 : 0x4000)), (uint8_t)(key / 8), y >= (kind == kBigTree ? 7 : rows(kind) - 1) ? SpareCell::kNoGreen : SpareCell::kWhole };
    }
  }
}

void Terrain::FindLogs(const Hd2dScene &s) {
  logs_.clear();
  auto tile = [&](int x, int y) { return s.words[I(x, y)] & 0x3ff; };
  for (int y = 6; y + 2 < h_; y++) {
    for (int x = 3; x + 4 < w_; x++) {
      if (tile(x, y) != 0x15c || tile(x + 1, y) != 0x15c || tile(x - 1, y) != 0x164 || s.dark_world || !InWoods(I(x, y))) continue;
      int top = y;
      while (top > 2 && (tile(x, top - 1) == 0x14c || tile(x, top - 1) == 0x153)) top--;
      if (y - top < 2) continue;
      auto knot = [&](int row) {
        for (int k = -2; k < 4; k++)
          if (tile(x + k, row) == 0x156 || tile(x + k, row) == 0x157) return true;
        return false;
      };
      int plain = top;
      while (plain + 2 < y && (knot(plain) || knot(plain + 1))) plain++;
      logs_.push_back({ x - 2, top, y, plain, tile(x, top - 1) == 0x16f });
      for (int cy = top - 2; cy < y + 3; cy++)
        for (int cx = x - 3; cx < x + 5; cx++)
          if ((cx > x - 3 && cx < x + 4) || tile(cx, cy) == 0x114) tree_cells_.push_back(I(cx, cy));
    }
  }
}

// The part of a log in one row of cells: a tube that lies a little in the ground, with a
// wider rim at its open ends.
void Terrain::EmitLog(const Log &t, int row) {
  static const int kSides = 14;
  const float kRadius = 20, kSunk = 6, kTurn = 1.876f;  // as far around as it is above the ground
  const float x = x0_ + t.x * kCell + 24, u = t.x * kCell, front = t.front * kCell, end = front + 20, first = t.closed ? t.top * kCell + 6 : (t.top - 2) * kCell + 6;
  const float g = GroundAt(x, y0_ + end + 6), rim = 5;
  if (row < (int)(first / kCell) || row > (int)(end / kCell)) return;
  Vertex style{};
  style.material = kMatObject, style.u0 = u, style.u1 = u + 48, style.v0 = (t.top - 2) * kCell, style.v1 = front + 24;
  struct Edge { float z, size, u, ru, v, rv; };  // rv: the drawing follows an ellipse there, not the bark
  auto point = [&](const Edge &e, int k) {
    const float a = (2.0f * k / kSides - 1) * kTurn, sn = std::sin(a), cs = std::cos(a);
    Vertex v = style;
    v.x = x + e.size * kRadius * sn, v.y = g + std::max(e.size * (kSunk + kRadius * cs), -0.5f), v.z = y0_ + e.z + g;
    v.u = u + e.u + e.ru * (e.rv > 0 ? sn : a / kTurn), v.v = e.v - e.rv * cs;
    v.nx = sn, v.ny = cs, v.nz = 0;
    return v;
  };
  auto tube = [&](const Edge &a, const Edge &b, int facing) {  // 1: outside, -1: inside, 2: towards the camera
    for (int k = 0; k < kSides; k++) {
      Vertex q[4] = { point(a, k), point(b, k), point(b, k + 1), point(a, k + 1) };
      for (Vertex &v : q) {
        if (facing == 2) v.nx = 0, v.ny = 0.6f, v.nz = 0.8f;
        else if (facing < 0) v.nx = -v.nx, v.ny = -v.ny;
      }
      Quad(q[0], q[1], q[2], q[3]);
    }
  };
  const float from = std::max(first, (float)row * kCell), to = std::min(end - 1, (row + 1.0f) * kCell);
  const int shown = row >= t.top && row < t.front ? row : t.plain + ((row - t.plain) & 1);
  auto bark = [&](float z, float size) { return Edge{ z, size, 24, 18, shown * kCell + std::min(std::max(z - row * kCell, 0.05f), 7.95f), 0 }; };
  auto wide = [&](float z) {  // the closed end gets narrower like a stump
    const float d = t.closed ? (z - first) / 14 : 1;
    return d >= 1 ? 1.0f : 0.45f + 0.55f * std::sqrt(std::max(d * (2 - d), 0.0f));
  };
  const int parts = t.closed && row * kCell < first + 14 ? 4 : 1;
  for (int k = 0; k < parts && to > from; k++) {
    const float a = from + (to - from) * k / parts, b = from + (to - from) * (k + 1) / parts;
    tube(bark(a, wide(a)), bark(b, wide(b)), 1);
  }
  const Edge dark = { 0, 0.86f, 24, 0, front + 9.5f, 0 };
  auto inside = [&](float z) { Edge e = dark; e.z = z, e.size = std::min(0.86f, wide(z) * 0.86f); return e; };
  if (to > from) {
    const float back = t.closed ? first + 14 : first;
    if (to > back) tube(inside(std::max(from, back)), inside(to), -1);
    if (t.closed && back >= from && back < to) {  // the dark wall at its closed end
      Edge middle = inside(back);
      middle.size = 0.02f;
      tube(middle, inside(back), 2);
    }
    Vertex f[4] = { style, style, style, style };
    for (int k = 0; k < 4; k++) {
      f[k].x = x + (k < 2 ? -17 : 17), f[k].y = g + 0.3f, f[k].z = y0_ + g + 0.3f + (k == 0 || k == 3 ? from : to);
      f[k].u = u + 24, f[k].v = front + 9.5f, f[k].ny = 1;
    }
    Quad(f[0], f[1], f[2], f[3]);
  }
  if (row == (int)(first / kCell)) {
    if (t.closed) {
      tube({ first, 0.02f, 24, 18, t.plain * kCell + 0.5f, 0 }, { first, 0.45f, 24, 18, t.plain * kCell + 0.5f, 0 }, 1);
    } else {
      const Edge rims[3] = { { first - 1, 1.18f, 24, 13, front + 3, 0 }, { first + rim - 1, 1.14f, 24, 13, front + 4.9f, 0 }, { first + rim + 1, 1, 24, 13, front + 6, 0 } };
      tube(rims[0], rims[1], 1), tube(rims[1], rims[2], 1);
    }
  }
  if (row == (int)(end / kCell)) {
    const Edge rims[3] = { { end - rim - 2, 1, 24, 13, front + 2, 0 }, { end - rim, 1.14f, 24, 13, front + 2.9f, 0 }, { end, 1.18f, 24, 13, front + 4.9f, 0 } };
    tube(rims[0], rims[1], 1), tube(rims[1], rims[2], 1);
    tube({ end, 1.18f, 24, 22.5f, front + 13, 10.5f }, { end, 0.86f, 24, 17, front + 13, 6 }, 2);
    // The boards in the entrance lie on the ground.
    Vertex f[4] = { style, style, style, style };
    for (int k = 0; k < 4; k++) {
      const float dx = k < 2 ? -15 : 15, dz = k == 0 || k == 3 ? 14 : 22;
      f[k].x = x + dx, f[k].y = g + 0.5f, f[k].z = y0_ + g + 0.5f + front + dz - 1;
      f[k].u = u + 24 + dx, f[k].v = front + dz, f[k].ny = 1, f[k].lean = -1;
    }
    Quad(f[0], f[1], f[2], f[3]);
  }
}

// What is left of the burnt houses in the village of outcasts: low walls around a floor of boards. The drawing shows
// the top of a wall and below it, one cell high, its front.
void Terrain::FindRuins(const Hd2dScene &s) {
  const int n = w_ * h_;
  ruin_.assign(n, 0), ruin_floor_.assign(n, -1), ruin_side_ = -1;
  if (!s.dark_world) return;
  auto tile = [&](int x, int y) { return x < 0 || y < 0 || x >= w_ || y >= h_ ? 0 : s.words[I(x, y)] & 0x3ff; };
  auto boards = [](int t) { return t == 0x13c || t == 0x16e || t == 0x0fe; };
  for (int i = 0; i < n; i++) {
    if (from_[i] < 0 || from_[i] % 512 >= 128 || from_[i] / 512 < 192 || from_[i] / 512 >= 320) continue;  // elsewhere the tiles show other things
    const int x = i % w_, y = i / w_, t = tile(x, y);
    if (t >= 0x140 && t <= 0x142) ruin_[i] = 1;
    else if (t == 0x150) ruin_[i] = 1;
    else if (t == 0x146 || t == 0x147 || t == 0x151 || t == 0x156) ruin_[i] = 2;
    else if ((t == 0x10d || t == 0x11d) && boards(tile(x - 1, y))) ruin_[i] = 1;  // a beam that lies there
    else if (t == 0x0fe && (tile(x + 1, y) == 0x13c || tile(x + 2, y) == 0x13c || tile(x + 1, y) == 0x16e)) ruin_[i] = 3;
    else if (t == 0x13c || t == 0x16e) ruin_[i] = 4;  // some of the boards block the way, but they do not belong to the house
    if (t == 0x147 && ruin_side_ < 0) ruin_side_ = i;
  }
  for (int y = 1; y < h_; y++)
    for (int x = 0; x < w_; x++) {
      const int i = I(x, y);
      if (!ruin_[i] || ruin_[i] == 4) continue;
      if (ruin_[i] == 1 && (tile(x, y - 1) == 0x10d || tile(x, y - 1) == 0x11d || (tile(x, y) == 0x11d))) ;  // boards below the beam
      else if (ruin_[i] < 3 && ruin_[i - w_] && ruin_[i - w_] < 3) { ruin_floor_[i] = ruin_floor_[i - w_]; continue; }
      else if (ruin_[i] < 3 && !boards(tile(x, y - 1))) continue;
      for (int far = 1; far < 12 && ruin_floor_[i] < 0; far++)
        for (int d : { far, -far, -far * w_, far * w_ })
          if (i + d >= 0 && i + d < n && (s.words[i + d] & 0x3ff) == 0x13c) { ruin_floor_[i] = i + d; break; }
    }
}

void Terrain::EmitRuin(int x, int y) {
  const int i = I(x, y);
  const float kHigh = 8, l = x0_ + x * kCell, r = l + kCell, g = ground_[V(x, y + 1)], u = x * kCell, v = y * kCell;
  auto solid = [&](int cx, int cy) { return cx >= 0 && cx < w_ && cy >= 0 && cy < h_ && ruin_[I(cx, cy)] == 1; };
  struct Spot { float x, h, z, u, v; };
  auto face = [&](const Spot &a, const Spot &b, const Spot &c, const Spot &d, float nx, float ny, float nz, float cu, float cv) {
    auto at = [&](const Spot &p) { return Vertex{ p.x, g + p.h, y0_ + g + p.z, cu + p.u, cv + p.v, nx, ny, nz, kMatObject, 0, cu, cv, cu + kCell, cv + kCell }; };
    Quad(at(a), at(b), at(c), at(d));
  };
  if (ruin_[i] == 2) {  // the front stands on its lower edge
    const float z = v + kCell;
    face({ l, kHigh, z, 0, 0 }, { l, 0, z, 0, 8 }, { r, 0, z, 8, 8 }, { r, kHigh, z, 8, 0 }, 0, 0, 1, u, v);
    return;
  }
  const float z0 = v + kHigh, z1 = z0 + kCell, su = ruin_side_ % w_ * kCell, sv = ruin_side_ / w_ * kCell;
  face({ l, kHigh, z0, 0, 0 }, { l, kHigh, z1, 0, 8 }, { r, kHigh, z1, 8, 8 }, { r, kHigh, z0, 8, 0 }, 0, 1, 0, u, v);
  if (ruin_side_ < 0) return;
  if (!solid(x - 1, y)) face({ l, kHigh, z0, 0, 0 }, { l, 0, z0, 0, 8 }, { l, 0, z1, 8, 8 }, { l, kHigh, z1, 8, 0 }, -1, 0, 0, su, sv);
  if (!solid(x + 1, y)) face({ r, kHigh, z1, 0, 0 }, { r, 0, z1, 0, 8 }, { r, 0, z0, 8, 8 }, { r, kHigh, z0, 8, 0 }, 1, 0, 0, su, sv);
  if (!solid(x, y - 1)) face({ r, kHigh, z0, 0, 0 }, { r, 0, z0, 0, 8 }, { l, 0, z0, 8, 8 }, { l, kHigh, z0, 8, 0 }, 0, 0, -1, su, sv);
}

// The entrance at the foot of Death Mountain: a roof of three boards on two posts, 4 x 6 cells with their feet.
void Terrain::FindPorch(const Hd2dScene &s) {
  porch_ = -1;
  auto tile = [&](int x, int y) { return s.words[I(x, y)] & 0x3ff; };
  for (int y = 1; y + 6 < h_; y++)
    for (int x = 2; x + 6 < w_; x++)
      if (tile(x, y) == 0x17a && tile(x + 1, y) == 0x17b && tile(x + 3, y) == 0x17a && tile(x, y + 1) == 0x157 && tile(x, y + 3) == 0x128 && tile(x + 1, y + 3) == 0x1ef && tile(x, y + 5) == 0x11c) porch_ = I(x, y);
}

void Terrain::EmitPorch(int x, int y) {
  const float wx = x0_ + x * kCell, g = ground_[V(x + 2, y + 5)], foot = y0_ + (y + 5) * kCell + g, u = x * kCell, v = y * kCell;
  // Places are given from the left edge, the ground and the foot of the rock; rows and columns are those of the drawing.
  struct Spot { float x, h, z, u, v; };
  auto face = [&](const Spot &a, const Spot &b, const Spot &c, const Spot &d, float nx, float ny, float nz) {  // upper left, lower left, lower right, upper right
    const float ul = std::min({ a.u, b.u, c.u, d.u }), ur = std::max({ a.u, b.u, c.u, d.u }), vl = std::min({ a.v, b.v, c.v, d.v }), vr = std::max({ a.v, b.v, c.v, d.v });
    auto at = [&](const Spot &p) { return Vertex{ wx + p.x, g + p.h, foot + p.z, u + p.u, v + p.v, nx, ny, nz, kMatObject, 0, u + ul, v + vl, u + ur, v + vr }; };
    Quad(at(a), at(b), at(c), at(d));
  };
  // The posts are round, seven columns wide.
  for (float left : { 1.0f, 24.0f })
    for (int k = 0; k < 7; k++) {
      auto deep = [](float c) { return 0.5f + std::sqrt(std::max(3.5f * 3.5f - c * c, 0.0f)); };
      const float a = k - 3.5f, b = a + 1, za = deep(a), zb = deep(b), mid = (a + b) / 7;
      face({ left + k, 22, za, left + k, 25 }, { left + k, 0, za, left + k, 44 }, { left + k + 1, 0, zb, left + k + 1, 44 }, { left + k + 1, 22, zb, left + k + 1, 25 }, mid, 0, std::sqrt(1 - mid * mid));
    }
  // The boards, the lowest one first. Each lies on the one in front of it: its front, how thick it is there, how far
  // it reaches back, the rows of its upper side and of its front.
  static const struct { float z, low, high, deep, v0, v1, v2; } kBoards[3] = { { 6.5f, 21, 24, 6.8f, 14, 20, 23 }, { 0.2f, 23.6f, 26.1f, 6.4f, 8, 13, 14 }, { -5.7f, 25.8f, 28.3f, 7.4f, 1, 7, 8 } };
  for (const auto &b : kBoards) {
    const float back = b.high + 0.12f * b.deep;
    face({ 0, back, b.z - b.deep, 0, b.v0 }, { 0, b.high, b.z, 0, b.v1 }, { 32, b.high, b.z, 32, b.v1 }, { 32, back, b.z - b.deep, 32, b.v0 }, 0, 0.993f, 0.119f);
    face({ 0, b.high, b.z, 0, b.v1 }, { 0, b.low, b.z, 0, b.v2 }, { 32, b.low, b.z, 32, b.v2 }, { 32, b.high, b.z, 32, b.v1 }, 0, 0, 1);
    for (int side = 0; side < 2; side++) {  // the ends of the boards have the dark brown of the front
      const float sx = side * 32.0f, za = side ? b.z : b.z - b.deep, zb = side ? b.z - b.deep : b.z, ha = side ? b.high : back, hb = side ? back : b.high;
      face({ sx, ha, za, 4, 21 }, { sx, ha - (b.high - b.low), za, 4, 22 }, { sx, hb - (b.high - b.low), zb, 5, 22 }, { sx, hb, zb, 5, 21 }, side ? 1.0f : -1.0f, 0, 0);
    }
  }
}

// The rib cages Link walks through in the woods of the dark world: a spine and a pair of ribs every two rows.
void Terrain::FindRibs(const Hd2dScene &s) {
  rib_cages_.clear();
  if (!s.dark_world) return;
  auto tile = [&](int x, int y) { return s.words[I(x, y)] & 0x3ff; };
  for (int y = 0; y + 4 < h_; y++) {
    for (int x = 2; x + 3 < w_; x++) {
      if (!InWoods(I(x, y)) || tile(x, y) != 0x10f || (s.words[I(x, y)] & 0x8000) || tile(x + 1, y) != 0x10f || tile(x, y + 1) != 0x11f || tile(x - 2, y + 1) != 0x140) continue;
      int last = y + 2;
      while (last + 2 < h_ && (tile(x, last) == 0x16b || tile(x, last) == 0x11f)) last++;
      if (tile(x, last) != 0x10f) continue;
      rib_cages_.push_back({ x - 2, y, last });
      for (int cy = y; cy < last + 2; cy++)
        for (int cx = x - 2; cx < x + 4; cx++)
          if ((cy > y && cy <= last) || (cy == y && (cx == x || cx == x + 1)) || (cy > last && cx != x && cx != x + 1)) tree_cells_.push_back(I(cx, cy));
    }
  }
}

// What stands in one row of cells.
void Terrain::EmitRibs(const RibCage &t, int row) {
  const float kApex = 27, kMiddle = 9, kWide = 21.5f;  // heights of the spine and of the widest place of a rib
  const int kBack = 20;  // the drawing shows the spine this far above the feet
  const float x = x0_ + t.x * kCell + 24, u = t.x * kCell, from = t.top * kCell + kBack, to = (t.last + 1) * kCell + kBack - 1;
  const float g = GroundAt(x, y0_ + to + 8);
  Vertex style{};
  style.material = kMatObject, style.u0 = u, style.u1 = u + 48, style.v0 = t.top * kCell, style.v1 = (t.last + 2) * kCell;
  if ((row + 1) * kCell <= from || row * kCell > to) return;
  auto at = [&](float px, float py, float pz, float tu, float tv, float nx, float ny, float nz) {
    Vertex v = style;
    v.x = x + px, v.y = g + std::max(py, -0.5f), v.z = y0_ + pz + g, v.u = u + tu, v.v = tv, v.nx = nx, v.ny = ny, v.nz = nz;
    return v;
  };

  const int k = (int)std::floor((row * kCell - kBack) / (float)kCell + 1) - t.top - 1;
  // Ribs. Each step: place in the drawing across the bone, from its bright outer side to the dark inner one.
  static const float kDrawn[9][3] = { { 15, 1.3f, 7.5f }, { 12.5f, 1.3f, 7.6f }, { 10, 1.3f, 7.6f }, { 7.5f, 1.5f, 7.6f }, { 5.5f, 2.4f, 8 }, { 4.5f, 3.4f, 8.6f }, { 3.5f, 4.4f, 9.6f }, { 2.5f, 6.2f, 11 }, { 2.5f, 9.6f, 12 } };
  static const int kSides = 6;
  if (k >= 0 && !(k & 1) && t.top + 1 + k < t.last) {
    const float v0 = (t.top + 1 + k) * kCell, z = v0 + 4 + kBack;
    for (int side = -1; side <= 1; side += 2) {
      auto point = [&](int step, int c) {
        const float a = step / 8.0f * 2.06f, sn = std::sin(a), cs = std::cos(a), thick = 2.9f - 0.17f * step;
        const float b = 2 * kPi * c / kSides, out = std::cos(b), south = std::sin(b);
        const float inner = (float)std::min(c, kSides - c) / (kSides / 2);
        const float *d = kDrawn[step];
        return at(side * (sn * kWide + sn * out * thick), kMiddle + cs * (kApex - kMiddle) + cs * out * thick, z + south * thick, side < 0 ? d[0] : 48 - d[0],
                  v0 + d[1] + (d[2] - d[1]) * inner, side * sn * out, cs * out, south);
      };
      for (int step = 0; step < 8; step++)
        for (int c = 0; c < kSides; c++) Quad(point(step, c), point(step + 1, c), point(step + 1, c + 1), point(step, c + 1));
    }
  }
  // Spine.
  const float a = std::max(from, (float)row * kCell), b = std::min(to, (row + 1.0f) * kCell);
  auto spine = [&](float z, int c) {
    const float e = kPi * (2.0f * c / 8), sn = std::sin(e), cs = std::cos(e);
    return at(3.6f * sn, kApex + 1 + 3.2f * cs, z, 24 + 3.9f * sn, z - kBack, sn, cs, 0);
  };
  for (int c = 0; c < 8 && b > a; c++) Quad(spine(a, c), spine(b, c), spine(b, c + 1), spine(a, c + 1));
  for (int end = 0; end < 2; end++) {
    const float z = end ? to : from;
    if (z < a || z > b || (end && b < to)) continue;
    for (int c = 0; c < 8; c++) {
      Vertex q[4] = { spine(z, c), spine(z, c + 1), at(0, kApex + 1, z, 24, z - kBack, 0, 0, 1), at(0, kApex + 1, z, 24, z - kBack, 0, 0, 1) };
      for (Vertex &v : q) v.nx = 0, v.ny = 0, v.nz = end ? 1 : -1, v.v = end ? to - kBack - 0.5f : from - kBack + 1.5f;
      Quad(q[0], q[1], q[2], q[3]);
    }
  }
  // A pair of thorns on every vertebra.
  const float v0 = std::floor((a - kBack) / kCell) * kCell, z = v0 + 3.2f + kBack;
  for (float dz = 0; dz < 9; dz += 8) {
    const float zt = z + dz;
    if (zt < a || zt >= b || zt + 1.5f > to) continue;
    for (int side = -1; side <= 1; side += 2) {
      for (int c = 0; c < 4; c++) {
        auto foot = [&](int n) {
          const float e = kPi / 2 * n;
          return at(side * 2.6f, kApex + 1.5f + 1.7f * std::cos(e), zt + 1.7f * std::sin(e), 24 + side * 3.5f, v0 + dz + 3.5f + 0.4f * std::sin(e), side * 0.3f, std::cos(e), std::sin(e));
        };
        const Vertex tip = at(side * 7.5f, kApex + 2.6f, zt - 1.2f, 24 + side * 5.5f, v0 + dz + 3.5f, side * 0.6f, 0.8f, 0);
        Quad(foot(c), foot(c + 1), tip, tip);
      }
    }
  }
}

// The skulls lying in the woods of the dark world, some with an open mouth that leads below, and
// the bones of the beast at the last entrance.
void Terrain::FindSkulls(const Hd2dScene &s) {
  skulls_.clear();
  if (!s.dark_world) return;
  auto tile = [&](int x, int y) { return s.words[I(x, y)] & 0x3ff; };
  auto claim = [&](int x0, int y0, int wide, int high) {  // all bones have the same colours
    for (int y = y0; y < y0 + high; y++)
      for (int x = x0; x < x0 + wide; x++)
        if ((s.words[I(x, y)] >> 10 & 7) == 6) tree_cells_.push_back(I(x, y));
  };
  for (int y = 0; y + 15 < h_; y++) {
    for (int x = 2; x + 10 < w_; x++) {
      if (!InWoods(I(x, y))) continue;
      if (tile(x, y) == 0x12d && tile(x + 1, y) == 0x120 && tile(x, y + 1) == 0x101) {
        const bool open = tile(x, y + 3) == 0x121;
        if (!open && tile(x, y + 3) != 0x14d) continue;
        skulls_.push_back({ x, y, open ? kOpenSkull : kSkullShut, x, y, 0 }), claim(x, y, 4, open ? 6 : 4);
      } else if (tile(x, y) == 0x114 && tile(x + 1, y) == 0x115 && tile(x + 2, y) == 0x12a) {
        if (tile(x + 3, y + 7) == 0x153) {  // its spine burns down from the end
          const int cells = tile(x + 3, y + 8) != 0x164 ? 8 : tile(x + 3, y + 10) != 0x164 ? 10 : tile(x + 3, y + 12) != 0x162 ? 12 : 14;
          skulls_.push_back({ x, y, kBeast, x, y, cells }), claim(x - 2, y, 12, cells);
        } else {
          skulls_.push_back({ x, y, kOpenBeast, x, y, 8 }), claim(x - 2, y, 12, 8);
        }
      } else if (tile(x + 1, y) == 0x154 && tile(x, y + 1) == 0x101 && tile(x, y + 3) == 0x14d) {  // its corners are hidden by roots
        for (const Skull &t : skulls_)
          if (t.kind == kSkullShut) {
            skulls_.push_back({ x, y, kSkullShut, t.x, t.y, 0 }), claim(x, y, 4, 4);
            break;
          }
      }
    }
  }
}

void Terrain::EmitSkull(const Skull &t) {
  // Half the width of the drawings in every row of pixels.
  static const uint8_t kShut[] = { 4, 6, 9, 10, 10, 11, 12, 12, 13, 14, 15, 15, 15, 14, 14, 14, 13, 12, 12, 12, 12, 11, 11, 13, 12, 11, 11, 9, 7, 5, 5 };
  static const uint8_t kOpen[] = { 4, 6, 9, 10, 10, 11, 12, 12, 13, 14, 15, 15, 15, 14, 14, 14, 13, 12, 12, 12, 12, 11, 11, 9, 9, 8, 8, 8, 8, 8, 7 };
  static const uint8_t kHead[] = { 12, 14, 16, 18, 22, 24, 25, 28, 28, 29, 31, 31, 32, 32, 32, 32, 32, 32, 32, 32, 32, 32, 32, 32, 32, 32, 32, 32, 32, 32, 32, 32,
    32, 32, 32, 32, 32, 32, 32, 32, 32, 32, 31, 30, 30, 30, 29, 28 };
  static const uint8_t kJaw[] = { 10, 10, 10, 10, 10, 10, 8, 8, 8, 8, 7, 7, 7, 4 };
  const bool beast = t.kind == kBeast || t.kind == kOpenBeast;
  const float middle = beast ? 32 : 16, x = x0_ + t.x * kCell + middle, u = t.u * kCell + middle, top = t.y * kCell, down = t.v * kCell;
  const float g = GroundAt(x, y0_ + top + (beast ? 60 : 36));
  Vertex style{};
  style.material = kMatObject, style.u0 = u - middle - 16, style.u1 = u + middle + 16, style.v0 = down, style.v1 = down + (beast ? 112 : 48);
  struct Point { float x, y, z, u, v; };  // relative to the middle of the drawing on the ground
  auto quad = [&](const Point &a, const Point &b, const Point &c, const Point &d, bool turn) {
    const float px = c.x - a.x, py = c.y - a.y, pz = c.z - a.z, qx = d.x - b.x, qy = d.y - b.y, qz = d.z - b.z;
    float nx = py * qz - pz * qy, ny = pz * qx - px * qz, nz = px * qy - py * qx, len = std::sqrt(nx * nx + ny * ny + nz * nz);
    if (len < 1e-4f) return;
    if (turn) len = -len;
    nx /= len, ny = ny / len + 0.9f, nz /= len;  // the drawing has its own shades, so the light is soft
    len = std::max(std::sqrt(nx * nx + ny * ny + nz * nz), 0.1f);
    Vertex q[4] = { style, style, style, style };
    const Point *p[4] = { &a, &b, &c, &d };
    for (int k = 0; k < 4; k++)
      q[k].x = x + p[k]->x, q[k].y = g + std::max(p[k]->y, -0.5f), q[k].z = y0_ + top + p[k]->z + g, q[k].u = u + p[k]->u, q[k].v = down + p[k]->v, q[k].nx = nx / len, q[k].ny = ny / len, q[k].nz = nz / len;
    Quad(q[0], q[1], q[2], q[3]);
  };

  // A drawing blown up into a round body. Seen the way it was drawn it still looks the same: a point
  // at height y in front of z appears in row z - y. `foot`: the row that stands `lift` above the ground.
  auto body = [&](const uint8_t *half, int first, int rows, float foot, float lift, float thick, const std::function<float(float, float)> &carve) {
    const int kColumns = beast ? 20 : 12;
    auto wide = [&](int row) { return row <= 0 ? half[0] * 0.55f : row >= rows ? half[rows - 1] * 0.8f : (half[row - 1] + half[row]) * 0.5f; };
    auto point = [&](int row, int band, int k, bool back) {
      const float a = ((float)k / kColumns - 0.5f) * kPi, sn = std::sin(a), v = (float)(first + row), e = 2.0f * row / rows - 1;
      const float px = wide(row) * sn;
      float d = thick * std::sqrt(std::max(1 - e * e, 0.0f)) * std::sqrt(std::max(std::cos(a), 0.0f));
      d = back ? -0.8f * d : d - (carve && d > 0 ? std::min(carve(px, v), d) : 0);
      const float y = lift + (foot - v) / 2 + d * 0.707f;
      return Point{ px, y, v + y, (half[band] - 0.6f) * sn, first + band + (row > band ? 0.95f : 0.05f) };
    };
    for (int band = 0; band < rows; band++)
      for (int k = 0; k < kColumns; k++)
        for (int back = 0; back < 2; back++) {
          if (back && (band & 1)) continue;  // two rows at once are enough there
          const int below = std::min(band + 1 + back, rows);
          quad(point(band, band, k, back), point(below, band, k, back), point(below, band, k + 1, back), point(band, band, k + 1, back), back != 0);
        }
  };
  // A bone between two points, thick at the first one. It takes the colours it covers in the drawing.
  auto bone = [&](float xa, float ya, float za, float ra, float xb, float yb, float zb, float rb, float dv) {
    const int kSides = 6, kSteps = 4;
    auto point = [&](int step, int c) {
      const float f = (float)step / kSteps, a = 2 * kPi * c / kSides, rad = step == kSteps ? rb * 0.3f : ra + (rb - ra) * f;
      const float cy = ya + (yb - ya) * f, cz = za + (zb - za) * f, cx = xa + (xb - xa) * f;
      const bool upright = std::fabs(yb - ya) > std::fabs(xb - xa);
      Point p = { cx, cy, cz, cx, 0 };
      if (upright) p.x += rad * std::sin(a), p.z += rad * std::cos(a), p.u = cx + 0.7f * rad * std::sin(a), p.v = cz - cy + dv;
      else p.y += rad * std::cos(a), p.z += rad * std::sin(a), p.v = cz - cy + dv - 0.75f * rad * std::cos(a);
      return p;
    };
    for (int step = 0; step < kSteps; step++)
      for (int c = 0; c < kSides; c++) quad(point(step, c), point(step + 1, c), point(step + 1, c + 1), point(step, c + 1), xb > xa);
  };
  auto socket = [](float px, float py, float r, float deep) {
    const float d = (px * px + py * py) / (r * r);
    return d < 1 ? deep * (1 - d) : 0.0f;
  };

  // A lower jaw on the ground, with a rim of teeth. Low in the middle, where Link steps in.
  auto jaw = [&](const uint8_t *half, int rows, int first, float end) {
    static const float kAcross[] = { -1, -0.8f, -0.55f, -0.4f, 0, 0.4f, 0.55f, 0.8f, 1 };
    static const float kHigh[] = { 0, 1, 0.75f, 0.12f, 0.1f, 0.12f, 0.75f, 1, 0 };
    auto point = [&](int row, int band, int k) {
      const float v = (float)(first + row), y = 4.5f * kHigh[k] * std::min((end - row) / 4, 1.0f) + 0.2f;
      const float wide = row <= 0 ? half[0] : (half[row - 1] + half[std::min(row, rows - 1)]) * 0.5f;
      return Point{ wide * kAcross[k], y, v + y, (half[band] - 0.6f) * kAcross[k], first + band + (row > band ? 0.95f : 0.05f) };
    };
    for (int band = 0; band < rows; band++)
      for (int k = 0; k < 8; k++) quad(point(band, band, k), point(band + 1, band, k), point(band + 1, band, k + 1), point(band, band, k + 1), false);
  };

  if (t.kind == kSkullShut) {
    body(kShut, 1, 31, 32, 0, 11.5f, [&](float px, float v) { return socket(std::fabs(px) - 6.5f, v - 20, 4, 4.5f) - socket(px, (v - 21) * 0.6f, 3, 1.5f); });
    return;
  }
  if (t.kind == kOpenSkull) {
    const float kLift = 10;  // the upper teeth
    body(kOpen, 1, 31, 32, kLift, 11.5f, [&](float px, float v) { return socket(std::fabs(px) - 6.5f, v - 20, 4, 4.5f) - socket(px, (v - 21) * 0.6f, 3, 1.5f); });
    // The joints of the jaw.
    for (int side = -1; side <= 1; side += 2) {
      static const float kPost[][3] = { { 14, 1.5f, 24.5f }, { 11.5f, 3, 26.5f }, { 6, 3.6f, 30.5f }, { 2.5f, 3.4f, 33.5f }, { -0.4f, 2.6f, 35.5f } };
      auto point = [&](int k, int c) {
        const float a = 2 * kPi * c / 8, *d = kPost[k];
        return Point{ side * 11.2f + d[1] * std::sin(a), d[0], 37 + d[1] * std::cos(a), side * 11.2f + 0.8f * d[1] * std::sin(a), d[2] };
      };
      for (int k = 0; k < 4; k++)
        for (int c = 0; c < 8; c++) quad(point(k, c), point(k + 1, c), point(k + 1, c + 1), point(k, c + 1), false);
    }
    // The dark hollow of the mouth, and the back of the head around it.
    for (int k = 0; k < 8; k++) {
      auto wall = [&](int c, float y, float size, float tu, float tv) {
        const float a = kPi * c / 8;
        return Point{ -11.5f * size * std::cos(a), y, 37 - 12 * size * std::sin(a), tu, tv };
      };
      quad(wall(k, 15, 0.86f, 4.5f, 32.5f), wall(k, 0, 0.86f, 4.5f, 32.5f), wall(k + 1, 0, 0.86f, 4.5f, 32.5f), wall(k + 1, 15, 0.86f, 4.5f, 32.5f), false);
      quad(wall(k, 15, 1, 3.5f, 2.5f), wall(k, 0, 1, 3.5f, 2.5f), wall(k + 1, 0, 1, 3.5f, 2.5f), wall(k + 1, 15, 1, 3.5f, 2.5f), true);
    }
    const Point dark[4] = { { -10.5f, 0.2f, 26, 4.5f, 32.5f }, { -10.5f, 0.2f, 34, 4.5f, 32.5f }, { 10.5f, 0.2f, 34, 4.5f, 32.5f }, { 10.5f, 0.2f, 26, 4.5f, 32.5f } };
    quad(dark[0], dark[1], dark[2], dark[3], false);
    jaw(kJaw, 13, 33, 14.6f);
    return;
  }

  // The beast: a broad head, its spine on the ground with legs at both sides, and a small skull at the end.
  body(kHead, 0, 48, 49, 0, 17, [&](float px, float v) { return socket(std::fabs(px) - 13.5f, v - 38, 6, 5) + socket(px, v - 14, 5, 3) + (t.kind == kOpenBeast ? socket(px, v - 42, 11, 16) : socket(px, v - 44, 11, 7)) - socket(std::fabs(px) - 21, v - 14, 6, 2.5f); });
  for (int side = -1; side <= 1; side += 2) {
    bone(side * 27.0f, 13, 33, 4, side * 44.0f, 12, 34, 2.4f, 0);
    bone(side * 21.0f, 4, 56, 4, side * 36.0f, 3.5f, 57, 2.4f, 0);
    if (t.kind == kBeast) bone(side * 14.0f, 7, 55, 3, side * 9.5f, 0, 55.5f, 1.8f, 0);  // the teeth that hold the spine
    for (int pair = 0; pair < (t.cells - 8) / 2 && pair < 2; pair++) {
      const float z = 78 + pair * 16.0f;
      bone(side * 6.0f, 8, z, 3.6f, side * 20.0f, 8.6f, z + 0.5f, 2.6f, 0);
      bone(side * 19.0f, 8.6f, z + 0.5f, 2.4f, side * 23.0f, 0, z + 1, 1.2f, -0.4f);
    }
  }
  if (t.kind == kOpenBeast) {
    static const uint8_t kChin[] = { 16, 16, 16, 16, 16, 16, 16, 16, 15, 14, 13, 12, 10, 8, 6 };
    jaw(kChin, 15, 48, 16.5f);
    return;
  }
  const int length = std::min(t.cells * 8 - 47, 56);
  static const uint8_t kSpine[] = { 7, 8, 8, 8, 8, 7, 7, 7, 7, 7, 7, 7, 7, 8 };  // every four rows
  auto spine = [&](int row, int band, int k) {
    const float v = 47.0f + row, a = ((float)k / 10 - 0.5f) * 1.24f * kPi, joint = 1 - 0.09f * (((int)v - 40) % 8 == 0);
    const float half = kSpine[std::min(row / 4, 13)] * joint, end = std::min((length + 0.5f - row) / 7, 1.0f);
    const float y = std::max((3.5f + 6.5f * joint * std::cos(a)) * std::sqrt(std::max(end, 0.0f)), 0.0f);
    return Point{ half * std::sin(a), y, v + y, (half - 0.8f) * std::sin(a), 47 + band + (row > band ? 0.95f : 0.05f) };
  };
  for (int band = 0; band < length; band++)
    for (int k = 0; k < 10; k++) quad(spine(band, band, k), spine(band + 1, band, k), spine(band + 1, band, k + 1), spine(band, band, k + 1), false);
  for (int side = -1; side <= 1 && t.cells == 14; side += 2) {  // its fangs
    for (int band = 0; band < 8; band++) {
      static const float kAt[] = { 5.5f, 5.5f, 5.5f, 5.5f, 5, 4.5f, 4, 3, 2.5f };
      auto point = [&](int row, int k) {
        const float a = ((float)k / 4 - 0.5f) * kPi, r = row == 8 ? 0.4f : 2.4f - 0.12f * row, y = std::max((2.6f - 0.15f * row) * std::cos(a), 0.0f);
        return Point{ side * kAt[row] + r * std::sin(a), y, 102.5f + row + y, side * kAt[band] + 0.8f * r * std::sin(a), 102.5f + band + (row > band ? 0.95f : 0.05f) };
      };
      for (int k = 0; k < 4; k++) quad(point(band, k), point(band + 1, k), point(band + 1, k + 1), point(band, k + 1), false);
    }
  }
}

void Terrain::EmitBigTree(const BigTree &t) {
  if (t.kind == kOpenTree) return EmitOpenTree(t);
  if (t.kind == kStump || t.kind == kHollowStump) {
    const bool hollow = t.kind == kHollowStump;
    const float x = x0_ + t.x * kCell + 16, y = y0_ + t.y * kCell + (hollow ? 29.5f : 17), u = t.u * kCell, v = t.v * kCell;
    const float g = std::max(GroundAt(x, y), GroundAt(x, y + 13));
    Vertex style{};
    style.material = kMatObject, style.lean = -1, style.u0 = u, style.v0 = v, style.u1 = u + 32, style.v1 = v + (hollow ? 48 : 32);
    if (hollow) {
      static const Ring kRings[] = { { 14.5f, -0.5f, 34, 14.5f, 8, false }, { 13.4f, 5, 30, 13.6f, 7, false }, { 13, 15.5f, 16, 13, 11, false }, { 13, 15.5f, 14.7f, 12.6f, 11.3f, true }, { 0, 15.5f, 14.7f, 0, 0, true } };
      AppendRound(verts_, kRings, 5, x, y + g, g, u + 16, v, style);
      return;
    }
    static const Ring kRoots[] = { { 15, -0.5f, 16, 14.4f, 15, false }, { 12.6f, 2.6f, 15.5f, 12.6f, 11.5f, false }, { 9.5f, 5.5f, 14.5f, 11.8f, 10, false } };
    AppendRound(verts_, kRoots, 3, x, y + g, g, u + 16, v, style, 0.26f);
    static const Ring kWood[] = { { 10.4f, -1, 14.5f, 11.5f, 11, false }, { 10.6f, 7, 14, 11.4f, 9.6f, false }, { 10.6f, 7, 13.2f, 11.2f, 10.2f, true }, { 0, 7, 13.2f, 0, 0, true } };
    AppendRound(verts_, kWood, 4, x, y + g, g, u + 16, v, style);
    return;
  }
  if (t.kind == kWoodTree) {
    const float x = x0_ + t.x * kCell + 16, y = y0_ + t.y * kCell + 17, u = t.u * kCell, v = t.v * kCell;
    const float g = std::max(GroundAt(x, y), GroundAt(x, y + 14));
    Vertex style{};
    style.material = kMatObject, style.lean = -1, style.u0 = u, style.v0 = v, style.u1 = u + 32, style.v1 = v + 32;
    static const Ring kTrunk[] = { { 15, -0.5f, 18.4f, 14.4f, 11.6f, false }, { 12.6f, 2, 17.4f, 13.8f, 9, false }, { 10, 6.5f, 16.5f, 12.6f, 7, false } };
    AppendRound(verts_, kTrunk, 3, x, y + g, g, u + 16, v, style, 0.26f);
    style.lean = 0;
    static const Ring kCrown[] = { { 9, 5.2f, 23, 1, 0, true }, { 13.4f, 4.6f, 23, 2, 0, true }, { 13.4f, 4.6f, 11.7f, 12.4f, 11.3f, true }, { 14.3f, 6.2f, 11.7f, 11.2f, 10.2f, true },
      { 13.5f, 8.6f, 11.4f, 9.8f, 9, true }, { 10.6f, 10.9f, 10.8f, 7.4f, 6.8f, true }, { 5.6f, 12.4f, 10.3f, 3.8f, 3.5f, true }, { 0, 12.9f, 10, 0, 0, true } };
    AppendRound(verts_, kCrown, 8, x, y + g, g, u + 16, v, style, 0.05f);
    return;
  }
  const float x = x0_ + t.x * kCell + 32, y = y0_ + t.y * kCell + 53, u = t.u * kCell, v = t.v * kCell;
  const float g = std::max(GroundAt(x, y), GroundAt(x, y + 20));
  Vertex style{};
  style.material = kMatObject, style.lean = -1, style.u0 = u, style.v0 = v, style.u1 = u + 64, style.v1 = v + 80;
  static const Ring kTrunk[] = { { 27, -0.5f, 48, 28, 31, false }, { 22, 7, 53, 24, 14, false }, { 18, 18, 55.6f, 19, 0.6f, false } };
  AppendRound(verts_, kTrunk, 3, x, y + g, g, u + 32, v, style, 0.26f);
  style.lean = 0;
  // In spring about every second one is in blossom. That hangs on its place in the world, so it stays the same from every area.
  uint32_t own = (uint32_t)(int)x * 0x9E3779B1u ^ (uint32_t)(int)y * 0x85EBCA77u;
  own ^= own >> 15, own *= 0x2C1B3C6Du, own ^= own >> 13;
  if ((own & 15) < 7) style.material = kMatObject + 0.02f + 0.01f * ((own >> 8) % 3);
  AppendRound(verts_, kBigCrown, 9, x, y + g, g, u + 32, v, style, 0.05f);
}

bool Terrain::TreeBefore(float x, float y, int dir, Treetop *out) const {
  float best = 1e9f;
  for (const BigTree &t : trees_) {
    if (t.kind != kBigTree && t.kind != kWoodTree) continue;
    const bool big = t.kind == kBigTree;
    const float tx = x0_ + t.x * kCell + (big ? 32 : 16), ty = y0_ + t.y * kCell + (big ? 53 : 17), dx = tx - x, dy = ty - y, far = std::hypot(dx, dy);
    const float ahead = dir == 0 ? -dy : dir == 1 ? dy : dir == 2 ? -dx : dx;
    if (far > (big ? 50 : 32) || ahead < 2 || far >= best) continue;
    best = far, *out = { tx, ty, std::max(GroundAt(tx, ty), GroundAt(tx, ty + (big ? 20 : 14))), big ? 30.0f : 14.0f, big ? 22.0f : 6.0f, big ? 43.0f : 13.0f };
  }
  return best < 1e8f;
}

// The hollow one of the lumberjacks: the trunk of a big tree without its crown. Its rim is low in front, where Link
// climbs in. The roots are those of all the others, the inside comes from its own drawing on the map.
void Terrain::EmitOpenTree(const BigTree &t) {
  const float x = x0_ + t.x * kCell + 32, y = y0_ + t.y * kCell + 53, u = t.u * kCell, v = t.v * kCell, du = t.x * kCell, dv = t.y * kCell;
  const float g = std::max(GroundAt(x, y), GroundAt(x, y + 20)), z = y + g;
  const int kSides = 32;
  const float kStep = 2 * kPi / kSides;
  Vertex bark{}, wood{};
  bark.material = wood.material = kMatObject, bark.lean = wood.lean = -1;
  bark.u0 = u, bark.v0 = v, bark.u1 = u + 64, bark.v1 = v + 80, wood.u0 = du, wood.v0 = dv, wood.u1 = du + 64, wood.v1 = dv + 80;
  auto rim = [&](int k) {
    const float a = std::fabs(std::remainder(k * kStep, 2 * kPi));  // 0: in front
    const float t = std::min(std::max((a - 0.5f) / 0.6f, 0.0f), 1.0f);
    return 4 + 9.5f * t * t * (3 - 2 * t) + 1.5f * a / kPi;
  };
  auto wave = [](float at, float from, float wide) { const float t = std::fmod(at, 2 * wide); return from + (t < wide ? t : 2 * wide - t); };
  auto strip = [&](const Vertex &a, const Vertex &b, const Vertex &c, const Vertex &d) { verts_.insert(verts_.end(), { a, b, c, a, c, d }); };
  // One corner: angle, radius, height, place in the drawing, direction it looks in (outwards, up).
  auto at = [&](const Vertex &style, int k, float r, float h, float tu, float tv, float out, float up) {
    const float sn = std::sin(k * kStep), cs = std::cos(k * kStep), len = std::sqrt(out * out + up * up);
    Vertex q = style;
    q.x = x + r * sn, q.y = g + h, q.z = z + r * cs, q.u = tu, q.v = tv, q.nx = out / len * sn, q.ny = up / len, q.nz = out / len * cs;
    return q;
  };
  auto root = [&](int k, int row) {
    const float in = 1 - 0.26f * (1 - std::sqrt(std::fabs(std::cos(k * kStep * 4)))), sn = std::sin(k * kStep) * in, cs = std::fabs(std::cos(k * kStep)) * in, high = rim(k);
    if (row == 0) return at(bark, k, 27 * in, -0.5f, u + 32 + 28 * sn, v + 48 + 31 * cs, 0.8f, 0.6f);
    if (row == 1) return at(bark, k, 22 * in, std::min(7.0f, high * 0.7f), u + 32 + 24 * sn, v + 53 + 14 * cs, 0.85f, 0.5f);
    return at(bark, k, 18, high, u + 32 + 19 * sn, v + 55.6f + 0.6f * cs, 0.95f, 0.3f);
  };
  for (int k = 0; k < kSides; k++) {
    const float a = k * kStep, b = (k + 1) * kStep, ha = rim(k), hb = rim(k + 1);
    for (int row = 0; row < 2; row++) strip(root(k, row + 1), root(k, row), root(k + 1, row), root(k + 1, row + 1));
    const float ua = du + wave(a * 16, 27, 10), ub = du + wave(b * 16, 27, 10), pa = du + wave(a * 14 + 7, 24.5f, 15), pb = du + wave(b * 14 + 7, 24.5f, 15);
    strip(at(wood, k, 14.2f, ha, ua, dv + 60.5f, 0, 1), at(wood, k, 18, ha, ua, dv + 65.9f, 0, 1), at(wood, k + 1, 18, hb, ub, dv + 65.9f, 0, 1), at(wood, k + 1, 14.2f, hb, ub, dv + 60.5f, 0, 1));
    strip(at(wood, k, 14.2f, ha, pa, dv + 31.2f, -1, 0), at(wood, k, 14.2f, 0.4f, pa, dv + 31.2f + ha * 0.8f, -1, 0), at(wood, k + 1, 14.2f, 0.4f, pb, dv + 31.2f + hb * 0.8f, -1, 0), at(wood, k + 1, 14.2f, hb, pb, dv + 31.2f, -1, 0));
    // Its bottom looks down: no sun gets there.
    const Vertex middle = at(wood, k, 0, 0.4f, du + 32, dv + 48, 0, -1);
    verts_.insert(verts_.end(), { middle, at(wood, k, 14.2f, 0.4f, du + 30, dv + 50, 0, -1), at(wood, k + 1, 14.2f, 0.4f, du + 34, dv + 50, 0, -1) });
  }
}

void Terrain::PlaceObject(int x, int bottom, int faces, int top, bool card) {
  float gl = ground_[V(x, bottom + 1)], gr = ground_[V(x + 1, bottom + 1)];
  // Something small that stands on the edge of a cliff belongs to the upper side.
  auto foot = [&](int c) { return c >= 0 && c < w_ && IsObject(kind_[I(c, bottom)]) && (bottom + 1 >= h_ || !IsObject(kind_[I(c, bottom + 1)])); };
  int l = x, r = x;
  while (r - l < 5 && foot(l - 1)) l--;
  while (r - l < 5 && foot(r + 1)) r++;
  bool edge = false;
  if (patch_[I(x, top)] < 0 && r - l < 4) {
    float low = 1e9f, high = -1e9f;
    for (int c = l; c <= r + 1; c++) low = std::min(low, ground_[V(c, bottom + 1)]), high = std::max(high, ground_[V(c, bottom + 1)]);
    if (high - low > 6) gl = gr = high, edge = true;
  }
  // Domes and roofs keep the height of the whole object level, so use one base height.
  if (patch_[I(x, top)] >= 0 && kind_[I(x, top)] == kRoof)
    gl = gr = patches_[patch_[I(x, top)]].ground;
  float h = 0;
  int row = 0;
  for (int y = bottom; y >= top; y--, row++) {
    int i = I(x, y);
    Corners &c = corner_[i];
    raised_[i] = 1, card_[i] = card;
    face_row_[i] = bottom, face_count_[i] = faces;
    if (row < faces) {
      c.sw = gl + h, c.se = gr + h;
      h += kCell;
      c.nw = gl + h, c.ne = gr + h;
    } else if (kind_[i] == kCanopy) {
      const Patch &p = patches_[patch_[i]];
      gl = gr = p.ground, h = std::max((p.wall_rows ? p.wall_rows : 3) * kCell, h);
      c.sw = gl + h + dome_[V(x, y + 1)], c.se = gr + h + dome_[V(x + 1, y + 1)];
      c.nw = gl + h + dome_[V(x, y)], c.ne = gr + h + dome_[V(x + 1, y)];
    } else if (kind_[i] == kRoof) {
      int left = 0, right = 0;
      while (left < kRoofSlopeCells && x - left - 1 >= 0 && kind_[I(x - left - 1, y)] == kRoof) left++;
      while (right < kRoofSlopeCells && x + right + 1 < w_ && kind_[I(x + right + 1, y)] == kRoof) right++;
      int front = row - faces;
      auto roof = [&](int side_l, int side_r, int f) {
        return kRoofSlope * std::max(0, std::min({ side_l, side_r, f, kRoofSlopeCells }));
      };
      c.sw = gl + h + roof(left, right + 1, front), c.se = gr + h + roof(left + 1, right, front);
      c.nw = gl + h + roof(left, right + 1, front + 1), c.ne = gr + h + roof(left + 1, right, front + 1);
    } else {
      // The top runs along the ground below it, so that hedges of different length meet
      // at the same height. Next to a cliff the ground is too steep to follow.
      auto follow = [&](float g, int vx) { return g + std::max(-2.0f, std::min(2.0f, ground_[V(vx, y + faces)] - g)); };
      c.sw = gl + h, c.se = gr + h;
      if (!edge) gl = follow(gl, x), gr = follow(gr, x + 1);
      c.nw = gl + h, c.ne = gr + h;
    }
  }
}

void Terrain::BuildColumn(int x) {
  int y = h_ - 1;
  while (y >= 0) {
    if (!IsObject(kind_[I(x, y)])) {
      y--;
      continue;
    }
    // Count the upright rows, then the rows on top of them.
    int f = y;
    Kind front = kind_[I(x, y)] == kWall ? kWall : kFace;
    bool loose = IsLiftable(attr_[I(x, y)]);
    while (f >= 0 && kind_[I(x, f)] == front && IsLiftable(attr_[I(x, f)]) == loose) f--;
    int faces = y - f;
    if (loose) {  // bushes, stones and signs never carry anything
      for (int b = y; b > f;) {
        int top = std::max(b & ~1, f + 1);
        uint8_t a = attr_[I(x, b)];
        if (int size = a == 0x50 || a == 0x51 ? 2 : StoneSize(a)) {
          if (PlaceStone(x, b, size, a == 0x50 || a == 0x51 ? kBushShape : size == 4 ? kBigStoneShape : kSmallStoneShape)) {
            b -= size;
            continue;
          }
        }
        PlaceObject(x, b, b - top + 1, top, true);
        b = top - 1;
      }
      y = f;
      continue;
    }
    if (front == kFace && f >= 0 && kind_[I(x, f)] == kWall) {
      if (faces > 1) {  // something standing right in front of a house
        for (int b = y; b > f; b -= 2) PlaceObject(x, b, std::min(2, b - f), std::max(b - 1, f + 1), true);
      }
      y = f;
      continue;
    }
    Kind above = f >= 0 ? kind_[I(x, f)] : kFlat;
    if (!IsObject(above) || above == kFace) {
      // Only upright cells: fences, bushes, pots and signs are one 16x16 block per object.
      int bottom = y;
      uint8_t a = attr_[I(x, y)];
      if (faces > 5 || a == 0x27) {
        while (bottom > f) {
          int top = std::max(a == 0x27 ? bottom & ~1 : bottom - 3, f + 1);
          PlaceObject(x, bottom, bottom - top + 1, top, true);
          bottom = top - 1;
        }
      } else {
        PlaceObject(x, y, faces, f + 1, true);
      }
      y = f;
      continue;
    }
    int t = f;
    while (t >= 0 && kind_[I(x, t)] == above) t--;
    if (above == kTop) {
      // A small object that ends in upright cells again (a little tree) is a single standing card.
      int e = t;
      while (e >= 0 && kind_[I(x, e)] == kFace) e--;
      if (e < t && y - e <= 5) {
        PlaceObject(x, y, y - e, e + 1, true);
        y = e;
        continue;
      }
      if (faces == 0) {  // solid ground without a visible front: leave it flat
        y = t;
        continue;
      }
    }
    if (above == kRoof && faces > 0)
      faces = std::min(faces + 1, y - t);  // the eaves belong to the wall
    if (faces == 0)
      faces = above == kCanopy ? (patches_[patch_[I(x, y)]].wall_rows ? 0 : std::min(3, y - t)) : std::min(2, y - t);  // the foot is hidden or cut off
    PlaceObject(x, y, faces, t + 1);
    y = t;
  }
}

void Terrain::Quad(const Vertex &a, const Vertex &b, const Vertex &c, const Vertex &d) {
  verts_.push_back(a), verts_.push_back(b), verts_.push_back(c);
  verts_.push_back(a), verts_.push_back(c), verts_.push_back(d);
}

// A cell of rock that the edge of a plain runs through: level up to the edge, then down.
// <q> are its corners: north west, south west, south east, north east.
bool Terrain::Bent(int x, int y, const Vertex *q) {
  const int at[4] = { V(x, y), V(x, y + 1), V(x + 1, y + 1), V(x + 1, y) };
  int inside = 0;
  for (int k = 0; k < 4; k++) inside += inner_[at[k]] != 0;
  if (inside == 0 || inside == 4) return false;
  bool bends = false;
  std::vector<Vertex> level, rock;
  for (int k = 0; k < 4; k++) {
    const int o = (k + 1) & 3;
    const bool in = inner_[at[k]] != 0, in2 = inner_[at[o]] != 0;
    (in ? level : rock).push_back(q[k]);
    if (in == in2) continue;
    // The part of this side that is ground, as both cells beside it see it.
    const float t = k == 0 ? cross_[1][at[0]] : k == 1 ? cross_[0][at[1]] : k == 2 ? cross_[1][at[3]] : cross_[0][at[0]];
    const Vertex &a = in ? q[k] : q[o], &b = in ? q[o] : q[k];
    if (t == 1) {
      level.push_back(b);
      if (in) rock.push_back(b);
      continue;
    }
    bends = true;
    Vertex e = b;
    e.x = a.x + (b.x - a.x) * t, e.y = a.y;
    e.u = a.u + (b.u - a.u) * t, e.v = a.v + (b.v - a.v) * t;
    e.z = (a.z - a.y) + ((b.z - b.y) - (a.z - a.y)) * t + a.y;
    level.push_back(e), rock.push_back(e);
  }
  if (!bends || (inside == 2 && inner_[at[0]] == inner_[at[2]])) return false;
  float low = 1e9f, high = -1e9f;
  for (const Vertex &v : level) low = std::min(low, v.y), high = std::max(high, v.y);
  if (high - low < 0.1f)
    for (Vertex &v : level) v.nx = 0, v.ny = 1, v.nz = 0;
  auto fan = [&](const std::vector<Vertex> &p) {
    for (size_t k = 2; k < p.size(); k++) verts_.push_back(p[0]), verts_.push_back(p[k - 1]), verts_.push_back(p[k]);
  };
  fan(level), fan(rock);
  return true;
}

bool Terrain::StoneBorder(int x, int y) const {
  if (x < 0 || y < 0 || x + 1 >= w_ || y + 1 >= h_) return false;
  return rim_[I(x, y)] == 2 || rim_[I(x + 1, y)] == 2 || rim_[I(x, y + 1)] == 2 || rim_[I(x + 1, y + 1)] == 2;
}

// A low wall with bevelled edges for one square of 16 pixels. Its front is as high as it is
// drawn, so it stands upright and no pixel gets stretched.
void Terrain::EmitStoneBorder(int x, int y) {
  const float kHigh = 6;
  auto stairs = [&](int cx) { return cx >= 0 && cx < w_ && kind_[I(cx, y)] == kStairs; };  // it ends at their banister
  const bool west = StoneBorder(x - 2, y) || stairs(x - 1), east = StoneBorder(x + 2, y) || stairs(x + 2), north = StoneBorder(x, y - 2), south = StoneBorder(x, y + 2);
  const bool across = west || east, along = north || south || !across;
  auto part = [](float a, float l, float r, float rise, float fall) { return std::max(0.0f, std::min(1.0f, std::min((a - l) / rise, (r - a) / fall))); };
  auto high = [&](float px, float py) {
    const float far = 100;
    float h = 0;
    if (across) h = std::min(part(py, 0, 14, 3, 6), part(px, west ? -far : along ? 2 : 0, east ? far : along ? 14 : 16, 3, 3));
    if (along) h = std::max(h, std::min(part(px, 2, 14, 3, 3), part(py, north ? -far : 0, south ? far : across ? 14 : 16, 3, 6)));
    return h * kHigh;
  };
  static const float kX[] = { 0, 2, 3, 5, 11, 13, 14, 16 }, kY[] = { 0, 3, 8, 10, 14, 16 };
  const float u = x * kCell, v = y * kCell, ground = cell_h_[I(x, y)];
  for (int b = 0; b + 1 < 6; b++) {
    for (int a = 0; a + 1 < 8; a++) {
      const float px[4] = { kX[a], kX[a], kX[a + 1], kX[a + 1] }, py[4] = { kY[b], kY[b + 1], kY[b + 1], kY[b] };
      Vertex q[4];
      float most = 0;
      for (int k = 0; k < 4; k++) {
        float h = high(px[k], py[k]);
        most = std::max(most, h);
        q[k] = { x0_ + u + px[k], ground + h, y0_ + v + py[k] + ground + h, u + px[k], v + py[k], 0, 1, 0, kMatGround, 0, u, v, u + 16, v + 16 };
      }
      if (most == 0) continue;
      const float ax = q[2].x - q[0].x, ay = q[2].y - q[0].y, az = q[2].z - q[0].z, bx = q[1].x - q[3].x, by = q[1].y - q[3].y, bz = q[1].z - q[3].z;
      float nx = az * by - ay * bz, ny = ax * bz - az * bx, nz = ay * bx - ax * by;
      if (ny < 0 || (ny == 0 && nz < 0)) nx = -nx, ny = -ny, nz = -nz;
      const float len = std::max(std::sqrt(nx * nx + ny * ny + nz * nz), 1e-4f);
      for (Vertex &c : q) c.nx = nx / len, c.ny = ny / len, c.nz = nz / len;
      // The fold runs from the highest to the lowest corner, as on a hipped roof.
      if (std::fabs(q[0].y - q[2].y) >= std::fabs(q[1].y - q[3].y)) Quad(q[0], q[1], q[2], q[3]);
      else Quad(q[1], q[2], q[3], q[0]);
    }
  }
}

// The Pyramid of Power is drawn with four platforms, and around each of them the wall is 8 cells
// wide on its three visible sides. So it is a solid with even slopes that meet in straight edges.
// The stairs, the cave and the cracked wall lie in these slopes.
void Terrain::BuildPyramid(const Hd2dScene &s) {
  static const int kPlatforms[4][3] = { { 248, 262, 214 }, { 236, 274, 228 }, { 222, 288, 242 }, { 210, 300, 256 } };  // west, east and south edge in the overworld
  static const int kLeft = 202, kRight = 308, kTop = 192, kBottom = 264, kRim = 10;
  static const uint16_t kRail[] = { 0x116, 0x117, 0x135, 0x145, 0x154, 0x155, 0x157, 0x164, 0x165, 0x174, 0x175 };
  const float kHigh = 44;  // of one platform; with it the pyramid is as steep at the back as in front
  pyramid_.assign(w_ * h_, 0);
  if (!s.dark_world) return;
  int first = -1;  // the cell in front of the lower left corner
  for (int i = 0; i < w_ * h_ && first < 0; i++)
    if (from_[i] == (kBottom + 2) * 512 + kLeft + 40) first = i;
  if (first < 0) return;
  const int ox = first % w_ - kLeft - 40, oy = first / w_ - kBottom - 2;
  const float low = ground_[V(first % w_, first / w_)];
  auto high = [&](int x, int y) {
    float h = low;
    for (const int *p : kPlatforms) h += kHigh * std::max(0.0f, std::min(1.0f, std::min(std::min(x - (p[0] - 8), p[1] + 8 - x), p[2] + 8 - y) / 8.0f));
    return h;
  };
  // The rock beside it is as high as in front of it.
  for (int y = kTop; y < kBottom; y++) {
    for (int k = 0; k <= kRim; k++) {
      for (int x : { kLeft - k, kRight + k }) {
        const int cx = x + ox, cy = y + oy, below = kBottom - 1 + oy;
        if (cx < 0 || cx > w_ || cy < 0 || below >= h_) continue;
        if (y < kBottom - 1) ground_[V(cx, cy)] = ground_[V(cx, below)];
      }
    }
  }
  for (int y = kTop; y < kBottom; y++) {
    for (int x = kLeft; x < kRight; x++) {
      const int cx = x + ox, cy = y + oy;
      if (cx < 0 || cy < 0 || cx >= w_ || cy >= h_ || from_[I(cx, cy)] != y * 512 + x) continue;
      const int i = I(cx, cy), tile = s.words[i] & 0x3ff;
      const float a = high(x, y), b = high(x + 1, y), c = high(x, y + 1), d = high(x + 1, y + 1);
      ground_[V(cx, cy)] = a, ground_[V(cx + 1, cy)] = b, ground_[V(cx, cy + 1)] = c, ground_[V(cx + 1, cy + 1)] = d;
      cell_h_[i] = (a + b + c + d) / 4;
      const bool level = a == d && b == c && a == b;
      pyramid_[i] = 1;
      if (kind_[i] != kStairs) kind_[i] = kFlat;
      patch_[i] = deck_[i] = bank_[i] = stage_[i] = ladder_[i] = -1;
      rim_[i] = level && std::find(std::begin(kRail), std::end(kRail), tile) != std::end(kRail) ? 2 : 0;
      cut_[i] = step_[i] = lip_[i] = 0;
      plains_[i] = std::max(plains_[i], 0);
      plain_[i] = -1;
    }
  }
}

// The wall ends a little above the landing stage in front of it. Closes the gap on this cell's sides.
// Hyrule Castle is drawn with one kind of wall: four rows high in front, one cell wide at the sides
// and at the back. So every storey is a block with a flat top, and where two of them meet the higher
// one counts. The blue walkway lies a little lower than the parapet around it.
void Terrain::BuildCastle(const Hd2dScene &s) {
  gate_ = -1;
  if (s.dark_world) return;
  int ox = 1 << 20, oy = 0;
  for (int i = 0; i < w_ * h_ && ox == 1 << 20; i++) {
    const int x = from_[i] % 512, y = from_[i] / 512;
    if (from_[i] >= 0 && x >= 214 && x < 298 && y >= 192 && y < 282) ox = i % w_ - x, oy = i / w_ - y;
  }
  if (ox == 1 << 20) return;
  struct Block { int x0, y0, x1, y1; };  // the flat top, in cells of the overworld; everything is the same on the other side of x = 256
  static const Block kWalls[] = { { 215, 150, 256, 212 }, { 217, 212, 225, 270 }, { 215, 238, 227, 250 }, { 215, 264, 249, 272 }, { 241, 264, 249, 278 }, { 235, 212, 256, 222 }, { 249, 267, 252, 270 } };
  static const Block kKeep[] = { { 218, 150, 256, 196 }, { 241, 150, 256, 202 } }, kTower[] = { { 244, 150, 256, 196 } };
  const float kHigh = 32, kDeep = 6;
  auto rise = [](const Block *b, int count, int x, int y) {
    if (x > 256) x = 512 - x;
    float f = 0;
    for (int k = 0; k < count; k++)
      f = std::max(f, std::min({ 1.0f - std::max(b[k].x0 - x, b[k].x1 == 256 ? 0 : x - b[k].x1), 1 - std::max(y - b[k].y1, 0) / 4.0f, 1.0f - std::max(b[k].y0 - y, 0) }));
    return std::max(f, 0.0f);
  };
  auto cell = [&](int x, int y) {  // of the overworld; -1 where this map shows something else
    const int cx = x + ox, cy = y + oy;
    return cx >= 0 && cy >= 0 && cx < w_ && cy < h_ && from_[I(cx, cy)] == y * 512 + x ? I(cx, cy) : -1;
  };
  float low = 0;
  const bool here = from_[I(kHd2dMargin, kHd2dMargin)] == 192 * 512 + 192;
  static const int kGround[][2] = { { 212, 220 }, { 302, 220 }, { 236, 240 }, { 276, 240 } };
  for (int k = 0; k < 4; k++) {  // seen from another area the lawn next to it counts, else the courtyard
    const int *p = kGround[here ? 3 - k : k], i = cell(p[0], p[1]);
    if (i < 0) continue;
    low = ground_[V(i % w_, i / w_)];
    break;
  }
  auto blue = [&](int x, int y) {
    const int i = cell(x, y);
    if (i < 0) return false;
    const int tile = s.words[i] & 0x3ff;
    return tile == 0x10f || tile == 0x12d || tile == 0x14b || tile == 0x14c || tile == 0x15b || tile == 0x15c || tile == 0x16b || tile == 0x16c;
  };
  auto high = [&](int x, int y) {
    const float wall = rise(kWalls, 7, x, y), keep = rise(kKeep, 2, x, y), tower = rise(kTower, 1, x, y);
    float h = low + wall * kHigh;
    if (wall == 1 && (blue(x, y) || blue(x - 1, y) || blue(x, y - 1) || blue(x - 1, y - 1))) h -= kDeep;
    if (keep > 0) h = std::max(h, low + kHigh - kDeep + keep * kHigh);
    if (tower > 0) h = std::max(h, low + 2 * kHigh - kDeep + tower * kHigh);
    return h;
  };
  for (int y = 192; y < 282; y++) {
    for (int x = 214; x < 298; x++) {
      const int i = cell(x, y);
      if (i < 0) continue;
      const bool gate = x >= 252 && x < 260 && y >= 266 && y < 274;
      if (gate && x == 252 && y == 266) gate_ = i, gate_low_ = low;
      if (!gate && rise(kWalls, 7, x, y) + rise(kWalls, 7, x + 1, y) + rise(kWalls, 7, x, y + 1) + rise(kWalls, 7, x + 1, y + 1) == 0) continue;
      const int cx = x + ox, cy = y + oy;
      const float a = high(x, y), b = high(x + 1, y), c = high(x, y + 1), d = high(x + 1, y + 1);
      if (here || y > 192) ground_[V(cx, cy)] = a, ground_[V(cx + 1, cy)] = b;  // the areas north of it end with their own ground
      ground_[V(cx, cy + 1)] = c, ground_[V(cx + 1, cy + 1)] = d;
      cell_h_[i] = (a + b + c + d) / 4;
      pyramid_[i] = gate ? 2 : 1, kind_[i] = kFlat;
      patch_[i] = deck_[i] = bank_[i] = stage_[i] = ladder_[i] = plain_[i] = -1;
      rim_[i] = cut_[i] = step_[i] = lip_[i] = 0;
      plains_[i] = std::max(plains_[i], 0);
    }
  }
}

void Terrain::EmitFoot(int x, int y, const Stage &p) {
  auto close = [&](int vx, int vy, int wx, int wy, int cell, float nx, float nz) {
    const float u = cell % w_ * kCell, v = cell / w_ * kCell;
    auto at = [&](int cx, int cy, bool top, float du) {
      const float h = top ? std::max(ground_[V(cx, cy)], p.high) : p.high;
      return Vertex{ x0_ + cx * kCell, h, y0_ + cy * kCell + h, u + du, v + 7.5f, nx, 0, nz, kMatGround, 0, u, v, u + kCell, v + kCell };
    };
    const float end = nz > 0 ? 0.5f : 7.5f;  // below the ladder just its dark edge, no rungs
    Quad(at(vx, vy, true, 0.5f), at(vx, vy, false, 0.5f), at(wx, wy, false, end), at(wx, wy, true, end));
  };
  const int i = I(x, y), first = p.first % w_;
  if (y == p.first / w_ && y > 0) close(x, y, x + 1, y, p.first - w_, 0, 1);
  if (x == first && x > 0) close(x, y, x, y + 1, i - 1, 1, 0);
  if (x == first + 3 && x < w_ - 1) close(x + 1, y, x + 1, y + 1, i + 1, -1, 0);
}

// One cell of such a bank, each pixel of the drawing with its own height and light.
void Terrain::EmitBank(int x, int y, const Vertex *q) {
  const std::array<float, 81> &drop = banks_[bank_[I(x, y)]];
  const float share = forest_[I(x, y)] ? 0.2f : 1;  // the woods are bushes on nearly level ground
  auto high = [&](int cx, int cy) {
    const float fx = cx / 8.0f, fy = cy / 8.0f;
    return (q[0].y * (1 - fx) + q[3].y * fx) * (1 - fy) + (q[1].y * (1 - fx) + q[2].y * fx) * fy - share * drop[cy * 9 + cx];
  };
  // Height usually moves what is drawn south by as much, so that it stays where one saw it. A cone is drawn with
  // its top 9 pixels north of its middle and is 31 high: moved that far it would lean towards the camera.
  const float south = cone_[I(x, y)] ? 9 / 31.0f : 1;
  auto at = [&](int cx, int cy) {
    Vertex v = q[0];
    const float fx = cx / 8.0f, fy = cy / 8.0f, level = (q[0].y * (1 - fx) + q[3].y * fx) * (1 - fy) + (q[1].y * (1 - fx) + q[2].y * fx) * fy;
    v.y = high(cx, cy), v.x += cx, v.z = q[0].z - q[0].y + cy + level + south * (v.y - level), v.u += cx, v.v += cy;
    return v;
  };
  if (std::all_of(drop.begin(), drop.end(), [&](float d) { return d == drop[0]; })) {
    // A little larger, so that no gap can show next to cells made of many small faces.
    Vertex v[4] = { at(0, 0), at(0, 8), at(8, 8), at(8, 0) };
    for (int k = 0; k < 4; k++) v[k].x += k < 2 ? -0.04f : 0.04f, v[k].z += k == 0 || k == 3 ? -0.04f : 0.04f;
    Quad(v[0], v[1], v[2], v[3]);
    return;
  }
  for (int cy = 0; cy < 8; cy++) {
    for (int cx = 0; cx < 8; cx++) {
      Vertex p[4] = { at(cx, cy), at(cx, cy + 1), at(cx + 1, cy + 1), at(cx + 1, cy) };
      // The light comes from a slightly wider surrounding, else single pixels would flicker.
      const int l = std::max(cx - 1, 0), r = std::min(cx + 2, 8), t = std::max(cy - 1, 0), b = std::min(cy + 2, 8);
      const float dx = (high(r, cy) + high(r, cy + 1) - high(l, cy) - high(l, cy + 1)) / (2 * (r - l));
      const float dy = (high(cx, b) + high(cx + 1, b) - high(cx, t) - high(cx + 1, t)) / (2 * (b - t));
      const float ny = std::max(1 + south * dy, 0.1f), len = std::sqrt(dx * dx * ny * ny + ny * ny + dy * dy);
      for (Vertex &v : p) v.nx = -dx * ny / len, v.ny = ny / len, v.nz = -dy / len;
      if (forest_[I(x, y)] && std::min({ -drop[cy * 9 + cx], -drop[cy * 9 + cx + 1], -drop[cy * 9 + cx + 9], -drop[cy * 9 + cx + 10] }) > 2.5f)  // it is dark below the bushes that stand on it
        for (Vertex &v : p) v.u = crown_art_.tone[1][0] + 0.5f, v.v = crown_art_.tone[1][1] + 0.5f, v.u0 = v.v0 = 0, v.u1 = (float)(w_ * kCell), v.v1 = (float)(crown_art_.high * kCell);
      Quad(p[0], p[1], p[2], p[3]);
    }
  }
}

void Terrain::EmitGround(const Hd2dScene &s) {
  // Under objects the ground continues with the texture of the nearest open cell.
  fill_.assign(w_ * h_, -1);
  // Only the most common ground tiles qualify, so no flower or shadow gets repeated.
  std::vector<int> queue, uses(1024, 0);
  auto open_ground = [&](int i) { return !raised_[i] && (attr_[i] == 0x48 || attr_[i] == 0x00) && !(s.dark_world && (s.words[i] & 0x3ff) == 0x1e3); };  // 0x1e3: the sky
  for (int i = 0; i < w_ * h_; i++)
    if (open_ground(i)) uses[s.words[i] & 0x3ff]++;
  std::vector<int> order(uses);
  std::nth_element(order.begin(), order.begin() + 2, order.end(), [](int a, int b) { return a > b; });
  int enough = std::max(order[2], 1);
  for (int i = 0; i < w_ * h_; i++)
    if (InWoods(i) && !raised_[i] && attr_[i] == 0x02) {  // the floor of the thickets blocks the way, but not their border
      if ((s.words[i] & 0x3ff) == (s.dark_world ? 0x137 : 0x100)) fill_[i] = i, queue.push_back(i);
    } else if (open_ground(i) && (!InWoods(i) || s.dark_world || (s.words[i] & 0x3ff) == 0x0aa) && uses[s.words[i] & 0x3ff] >= enough) fill_[i] = i, queue.push_back(i);
  for (size_t q = 0; q < queue.size(); q++) {
    int c = queue[q], x = c % w_, y = c / w_;
    const int nb[4] = { x > 0 ? c - 1 : -1, x < w_ - 1 ? c + 1 : -1, y > 0 ? c - w_ : -1, y < h_ - 1 ? c + w_ : -1 };
    for (int d : nb)
      if (d >= 0 && fill_[d] < 0) fill_[d] = fill_[c], queue.push_back(d);
  }
  for (const RibCage &t : rib_cages_)  // the path goes on below the bones like in front of them
    for (int y = t.top; y < t.last + 2; y++)
      for (int x = t.x; x < t.x + 6; x++) fill_[I(x, y)] = I(t.x + 2 + ((x ^ t.x) & 1), t.last + 1);

  // Behind the statues the wall goes on with the bricks beside them.
  auto brick = [&](int i) {
    const int tile = s.words[i] & 0x3ff;
    if ((tile < 0x100 || tile > 0x113 || (tile & 15) > 8 || tile == 0x104) && (tile < 0x140 || tile > 0x143)) return false;
    return pyramid_[i] && !raised_[i] && ground_[i / w_ * (w_ + 1) + i % w_] > ground_[(i / w_ + 1) * (w_ + 1) + i % w_] + 1;
  };
  for (int i = 0; i < w_ * h_; i++) {
    const int x = i % w_, y = i / w_;
    if (!raised_[i] || !pyramid_[i]) continue;
    if (ground_[V(x, y)] < ground_[V(x, y + 1)] + 1) {  // a platform goes on like beside them
      auto slab = [&](int c) { const int tile = s.words[c] & 0x3ef; return pyramid_[c] && !raised_[c] && (tile == 0x10e || tile == 0x10f); };
      for (int far = 2; far < 12; far += 2) {
        if (x - far >= 0 && slab(i - far)) { fill_[i] = i - far; break; }
        if (x + far < w_ && slab(i + far)) { fill_[i] = i + far; break; }
        if (y + far < h_ && slab(i + far * w_)) { fill_[i] = i + far * w_; break; }
      }
      continue;
    }
    for (int far = 4; far < 60; far += 4) {
      if (x - far >= 0 && brick(i - far)) { fill_[i] = i - far; break; }
      if (x + far < w_ && brick(i + far)) { fill_[i] = i + far; break; }
    }
  }

  // Beside the steps of its yard the floor goes on, not the sand.
  for (int i = 0; i < w_ * h_ && yard_ >= 2 * w_; i++)
    if (raised_[i] && from_[i] >= 422 * 512 && from_[i] < 447 * 512 && from_[i] % 512 > 26 && from_[i] % 512 < 49) fill_[i] = yard_ - 2 * w_;
  // The wall at its back stands a little further south than it is drawn, there the sand is seen.
  for (int i = 2 * w_; i < w_ * h_ && yard_ >= 0; i++) {
    if (!raised_[i] || from_[i] < 0) continue;
    const int x = from_[i] % 512, y = from_[i] / 512;
    if (y == 422 && x >= 26 && x < 50 && (x < 35 || x > 40)) fill_[i] = i - 2 * w_;
    else if (YardBack(i) && y < 422) fill_[i] = x == 35 ? i - 2 : x == 40 ? i + 2 : i;
  }

  // The stripes of the desert go on below cacti and skeletons.
  for (const auto &p : props_) {
    if (p.second != kCactus && p.second != kSkeleton && p.second != kTablet) continue;
    const int wide = p.second == kSkeleton ? 4 : 2, rows = p.second == kSkeleton ? 4 : 3;
    for (int k = 0; k < wide * rows; k++) {
      const int x = p.first % w_ + k % wide, y = p.first / w_ + k / wide, i = I(x, y);
      auto same = [&](int cx) { return cx >= 0 && cx < w_ && !raised_[I(cx, y)] && (p.second == kTablet || (s.words[I(cx, y)] & 0x3ff) == 0x10e + (x & 1) + (y & 1) * 16); };
      for (int far = 2; far < 24; far += 2) {
        if (same(x - far)) { fill_[i] = I(x - far, y); break; }
        if (same(x + far)) { fill_[i] = I(x + far, y); break; }
      }
    }
  }

  // Behind the turrets of the castle its wall goes on like beside them.
  for (const auto &p : props_) {
    if (p.second != kTurret && p.second != kPlinth) continue;
    const int wide = p.second == kTurret ? 4 : 2, rows = p.second == kTurret ? 7 : 4;
    for (int k = 0; k < wide * rows; k++) {
      const int i = p.first + k % wide + k / wide * w_;
      if (i >= w_ * h_ || !raised_[i]) continue;
      auto wall = [&](int d) {  // is there nothing but wall on this side?
        const int c = p.first + 3 * w_ + d;
        return p.second == kPlinth || (c >= 0 && c + 3 < w_ * h_ && (s.words[c] & 0x3ff) == 0x171 && (s.words[c + 3] & 0x3ff) == 0x171);
      };
      for (int d : { -wide, wide })
        if (wall(d) && i % w_ + d >= 0 && i % w_ + d < w_ && !raised_[i + d] && stone_[i + d] == kNoShape) { fill_[i] = i + d; break; }
    }
  }

  auto normal = [&](int x, int y, Vertex &v) {
    int xl = std::max(x - 1, 0), xr = std::min(x + 1, w_), yu = std::max(y - 1, 0), yd = std::min(y + 1, h_);
    float dx = (ground_[V(xr, y)] - ground_[V(xl, y)]) / ((xr - xl) * kCell);
    float hu = ground_[V(x, yu)], hd = ground_[V(x, yd)];
    float dz = (yd - yu) * kCell + hd - hu;  // depth between the two rows
    float ny = std::max(dz, 1.0f), nz = hu - hd;
    float len = std::sqrt(dx * dx * ny * ny + ny * ny + nz * nz);
    v.nx = -dx * ny / len, v.ny = ny / len, v.nz = nz / len;
  };

  // Endless lawn around the map, seen for a moment while scrolling in from another area.
  auto lawn = [&](float l, float t, float r, float b) {
    auto at = [](float x, float z) { return Vertex{ x, -6, z, 0, 0, 0, 1, 0, kMatLawn, 0, 0, 0, 1, 1 }; };
    Quad(at(l, t), at(l, b), at(r, b), at(r, t));
  };
  const float far = 2000, l = x0_, r = x0_ + w_ * kCell, t0 = y0_, b0 = y0_ + h_ * kCell;
  lawn(l - far, t0 - far, r + far, t0), lawn(l - far, b0, r + far, b0 + far);
  lawn(l - far, t0, l, b0), lawn(r, t0, r + far, b0);
  row_start_[0] = { 0, (int)verts_.size() };

  row_start_[1].clear();
  for (int y = 0; y < h_; y++) {
    row_start_[1].push_back((int)verts_.size());
    for (int x = 0; x < w_; x++) {
      int i = I(x, y);
      if (attr_[i] == kHd2dAttr_Stairwell) EmitStairwell(x, y);
      if (x % 2 == 0 && y % 2 == 0 && StoneBorder(x, y)) EmitStoneBorder(x, y);
      if (attr_[i] == kHd2dAttr_Stairwell || attr_[i] == kHd2dAttr_StairwellPart || pyramid_[i] == 3) continue;
      int t = raised_[i] && fill_[i] >= 0 && pyramid_[i] != 4 ? fill_[i] : i;
      bool dark = false;
      if (porch_ >= 0 && x >= porch_ % w_ && x < porch_ % w_ + 4 && y >= porch_ / w_ && y < porch_ / w_ + 6) {  // behind the boards there is rock, behind the posts the dark
        const int column = x - porch_ % w_, row = y - porch_ / w_;
        if (row < 2) t = i - 2 - (column & 2);
        else if (row == 2) t = I(porch_ % w_ + 1, y + 1), dark = true;
        else if (column == 0 || column == 3) t = I(porch_ % w_ + 1, row < 5 ? porch_ / w_ + 3 : y), dark = row < 5;
      }
      if (ruin_[i] && ruin_floor_[i] >= 0) t = ruin_floor_[i];
      const int stage = stage_[i];
      if (stage >= 0 && y < stages_[stage].first / w_ + 2) EmitFoot(x, y, stages_[stage]);
      if (stage >= 0) {
        const int first = stages_[stage].first;
        const float high = stages_[stage].high, z = y0_ + y * kCell + high;
        if (first == i) EmitBox(x0_ + x * kCell, x0_ + (x + 4) * kCell, z, z + 19, cell_h_[i + 2 * w_] - 5, high, x * kCell, y * kCell, y * kCell + 19, y * kCell + 24);
        if (y < first / w_ + 2) continue;  // all hidden below it
        t = I(x, first / w_ + 3);
      }
      const bool below = deck_[i] >= 0;
      if (below) {
        t = BelowDeck(x, y);
        if (raised_[t] && fill_[t] >= 0) t = fill_[t];
      }
      float u = (t % w_) * kCell, v = (t / w_) * kCell;
      float mat = sky_[i] ? kMatSky : kind_[t] == kWater ? kMatWater : kMatGround;
      float ice[4] = {};
      auto shallow = [&](int k) {  // softly from one cell to the next, or one would see their corners in the ice. -1: no water there
        const int vx = x + (k > 1), vy = y + (k == 1 || k == 2), far = 4;
        float all = 0, low = 0;
        for (int ny = std::max(vy - far, 0); ny < std::min(vy + far, h_); ny++)
          for (int nx = std::max(vx - far, 0); nx < std::min(vx + far, w_); nx++) {
            if (kind_[I(nx, ny)] != kWater || shore_[I(nx, ny)]) continue;
            static const std::vector<float> kFade = [] { std::vector<float> f(8); for (int d = 0; d < 8; d++) f[d] = std::exp(-(d - 3.5f) * (d - 3.5f) / 4.5f); return f; }();
            const float w = kFade[nx - vx + far] * kFade[ny - vy + far];
            all += w, low += attr_[I(nx, ny)] == 0x09 ? w : 0;
          }
        return all > 0 ? low / all : -1.0f;
      };
      if (mat == kMatGround && t == i) {  // banks: some of the water is drawn on them
        bool bank = false;
        for (int ny = std::max(y - 2, 0); ny <= std::min(y + 2, h_ - 1); ny++)
          for (int nx = std::max(x - 2, 0); nx <= std::min(x + 2, w_ - 1); nx++) bank |= kind_[I(nx, ny)] == kWater && attr_[I(nx, ny)] == 0x09;
        for (int k = 0; k < 4 && bank; k++) ice[k] = std::max(shallow(k), 0.0f);
      }
      if (mat == kMatWater) {  // how shallow it is around each corner: there it freezes, see uIce
        const int cx = t % w_, cy = t / w_;
        int bits = 0;
        for (int c = 0; c < 4; c++) {
          int all = 0, low = 0;
          for (int far = 0; far < 4 && !all; far++)  // the strip along a shore is like the water beside it
            for (int ny = cy + (c >> 1) - 1 - far; ny <= cy + (c >> 1) + far; ny++)
              for (int nx = cx + (c & 1) - 1 - far; nx <= cx + (c & 1) + far; nx++) {
                if (nx < 0 || ny < 0 || nx >= w_ || ny >= h_ || kind_[I(nx, ny)] != kWater || shore_[I(nx, ny)]) continue;
                all++, low += attr_[I(nx, ny)] == 0x09;
              }
          if (low && 2 * low >= all) bits |= 1 << c;
        }
        for (int k = 0; k < 4; k++) if ((ice[k] = shallow(k)) < 0) ice[k] = bits >> ((k > 1) + 2 * (k == 1 || k == 2)) & 1 ? 1.0f : 0.0f;
        shallows_ |= bits != 0, icy_[t] = (bits & 1) + (bits >> 1 & 1) + (bits >> 2 & 1) + (bits >> 3) >= 2;
      }
      bool edge = t != i || y == h_ - 1 - kHd2dMargin;  // must not blend with the texture of the object next to it or the next area
      for (int yy = std::max(y - 1, 0); yy <= std::min(y + 1, h_ - 1); yy++)
        for (int xx = std::max(x - 1, 0); xx <= std::min(x + 1, w_ - 1); xx++) edge |= raised_[I(xx, yy)] != 0;
      Vertex q[4];
      const int ox[4] = { 0, 0, 1, 1 }, oy[4] = { 0, 1, 1, 0 };
      const bool sea = (kind_[i] == kWater || afloat_[i]) && !below;
      auto high = [&](int vx, int vy) {
        if (pyramid_[i] == 2) {  // the gate of the castle stands over the path: roof and front
          const int row = vy - gate_ / w_;
          return gate_low_ + 32 * (row < 1 ? 0.0f : std::min(1.0f, (8 - row) / 4.0f));
        }
        return sea ? std::min(ground_[V(vx, vy)], sea_[V(vx, vy)]) : ground_[V(vx, vy)];
      };
      const float g0 = high(x, y);
      bool level = std::fabs(high(x + 1, y) - g0) + std::fabs(high(x, y + 1) - g0) + std::fabs(high(x + 1, y + 1) - g0) < 0.1f;
      for (int k = 0; k < 4; k++) {
        int vx = x + ox[k], vy = y + oy[k];
        float g = high(vx, vy);
        q[k] = { x0_ + vx * kCell, g, y0_ + vy * kCell + g, u + ox[k] * kCell, v + oy[k] * kCell, 0, 1, 0, mat, 0, 0, 0, w_ * kCell, h_ * kCell };
        if (edge) q[k].u0 = u, q[k].v0 = v, q[k].u1 = u + kCell, q[k].v1 = v + kCell;
        q[k].material += mat == kMatWater ? 0.3f * ice[k] : 0.008f * ice[k];
        normal(vx, vy, q[k]);
        if (level) q[k].nx = 0, q[k].ny = 1, q[k].nz = 0;
        if (!below && (raised_[i] || litter_[i]) && plain_[i] >= 0) q[k].u = q[k].u0 = plain_[i] % w_ * kCell + 0.5f, q[k].v = q[k].v0 = plain_[i] / w_ * kCell + 0.5f, q[k].u1 = q[k].u + 1, q[k].v1 = q[k].v + 1;
        if (dark) q[k].u = u + 4.5f, q[k].v = v + 4.5f;
      }
      if (pyramid_[i]) {  // flat sides and sharp edges
        const bool turn = q[1].y + q[3].y > q[0].y + q[2].y;
        for (int k = 0; k < 2; k++) {
          Vertex c[3] = { q[turn], q[turn + 1 + k], q[(turn + 2 + k) & 3] };
          const float ax = c[1].x - c[0].x, ay = c[1].y - c[0].y, az = c[1].z - c[0].z, bx = c[2].x - c[0].x, by = c[2].y - c[0].y, bz = c[2].z - c[0].z;
          float nx = ay * bz - az * by, ny = az * bx - ax * bz, nz = ax * by - ay * bx;
          const float len = std::max(std::sqrt(nx * nx + ny * ny + nz * nz), 1e-4f);
          for (Vertex &p : c) p.nx = nx / len, p.ny = ny / len, p.nz = nz / len, verts_.push_back(p);
        }
        continue;
      }
      if (step_[i] && std::max(q[0].y - q[1].y, q[3].y - q[2].y) > 24) {
        // The drop below this ledge is not drawn. The ledge stays level, and what lies at
        // the foot of the drop goes on up to it.
        Vertex low[2] = { q[1], q[2] };
        for (int k = 0; k < 2; k++) {
          Vertex &v = q[k + 1];
          v.y = q[k ? 3 : 0].y, v.z = y0_ + (y + 1) * kCell + v.y;
        }
        Quad(q[0], q[1], q[2], q[3]);
        Vertex face[4] = { q[1], low[0], low[1], q[2] };
        int open = x;  // rock at the foot of the drop would be stretched, so take the nearest open cell
        for (int far = 0; far < 48; far++) {
          if (x - far >= 0 && cut_[I(x - far, y + 1)] && plains_[I(x - far, y + 1)] >= 0) { open = x - far; break; }
          if (x + far < w_ && cut_[I(x + far, y + 1)] && plains_[I(x + far, y + 1)] >= 0) { open = x + far; break; }
        }
        for (int k = 0; k < 4; k++) {
          Vertex &v = face[k];
          v.v = (y + 1) * kCell + (k == 1 || k == 2 ? 7.5f : 0.5f), v.nx = 0, v.ny = 1, v.nz = 0;
          v.u0 = open * kCell, v.u1 = v.u0 + kCell, v.u = v.u0 + (k < 2 ? 0.5f : 7.5f), v.v0 = (y + 1) * kCell, v.v1 = v.v0 + kCell;
        }
        Quad(face[0], face[1], face[2], face[3]);
        continue;
      }
      // Where the water has no bank, its side goes up to what lies next to it.
      for (int k = 0; k < 4 && sea; k++) {
        const int o = (k + 1) & 3, dx = k == 0 ? -1 : k == 2 ? 1 : 0, dy = k == 1 ? 1 : k == 3 ? -1 : 0;
        const float up = ground_[V(x + ox[k], y + oy[k])], up2 = ground_[V(x + ox[o], y + oy[o])];
        if (x + dx < 0 || y + dy < 0 || x + dx >= w_ || y + dy >= h_ || up + up2 < q[k].y + q[o].y + 0.1f) continue;
        const int d = I(x + dx, y + dy);
        if (bank_[d] >= 0 || ((kind_[d] == kWater || afloat_[d]) && deck_[d] < 0)) continue;
        Vertex a = q[k], b = q[o];
        a.z += up - a.y, a.y = up, b.z += up2 - b.y, b.y = up2;
        Quad(a, q[k], q[o], b);
      }
      if (bank_[i] >= 0 && !below) {
        EmitBank(x, y, q);
        // Rock beside it does not sink with it, so the side goes up to it.
        const std::array<float, 81> &drop = banks_[bank_[i]];
        for (int k = 0; k < 4 && falls_; k++) {
          const int o = (k + 1) & 3, dx = k == 0 ? -1 : k == 2 ? 1 : 0, dy = k == 1 ? 1 : k == 3 ? -1 : 0;
          if (x + dx < 0 || y + dy < 0 || x + dx >= w_ || y + dy >= h_) continue;
          const int d = I(x + dx, y + dy);
          if (bank_[d] >= 0 || kind_[d] == kWater || afloat_[d]) continue;
          auto at = [&](int step, bool low) {
            const float t = step / 8.0f;
            const int cx = (int)std::lround(8 * (ox[k] + (ox[o] - ox[k]) * t)), cy = (int)std::lround(8 * (oy[k] + (oy[o] - oy[k]) * t));
            Vertex v = q[k];
            const float fall = low ? drop[cy * 9 + cx] : 0;
            v.x += (q[o].x - q[k].x) * t, v.y += (q[o].y - q[k].y) * t - fall, v.z += (q[o].z - q[k].z) * t - fall;
            v.u = u + std::min(std::max((float)cx, 0.5f), 7.5f), v.v = y * kCell + std::min(std::max((float)cy, 0.5f), 7.5f);
            v.nx = 0, v.ny = 1, v.nz = 0;
            return v;
          };
          for (int step = 0; step < 8; step++)
            if (at(step, false).y - at(step, true).y > 0.01f || at(step + 1, false).y - at(step + 1, true).y > 0.01f) Quad(at(step, false), at(step, true), at(step + 1, true), at(step + 1, false));
        }
        continue;
      }
      if (below || plains_[i] >= 0 || !Bent(x, y, q)) {
        // Fold it along the drawn groove, not across.
        const int turn = std::fabs(q[0].y - q[2].y) > std::fabs(q[1].y - q[3].y);
        if (!below && !dark && stage < 0) floor_first_[i] = (int)verts_.size();
        for (int k = 0; k < 2; k++) {
          Vertex c[3] = { q[turn], q[turn + 1 + k], q[(turn + 2 + k) & 3] };
          const bool flat = std::fabs(c[1].y - c[0].y) + std::fabs(c[2].y - c[0].y) < 0.1f;  // the corner beside the rock stays level
          for (Vertex &p : c) {
            if (flat) p.nx = 0, p.ny = 1, p.nz = 0;
            verts_.push_back(p);
          }
        }
      }
      if (!below) continue;
      const Deck &d = decks_[deck_[i]];
      if (d.ropes) {
        EmitHangingBridge(s, d, x, y);
        continue;
      }
      const bool plain = (raised_[i] || litter_[i]) && plain_[i] >= 0;
      // The parapets of stone bridges are two cells wide. They stand up like a low wall: the drawing shows
      // their top and at the lower end their front, the sides get the stones of the top.
      const bool west = x < d.x0 + 2, parapet = y <= d.parapet && (west || x > d.x1 - 2);
      if (parapet) {
        const float high = 10, end = (d.parapet + 1) * kCell, px = x * kCell;
        auto at = [&](float X, float h, float Y, float u, float v) {  // h over the bridge at Y pixels
          const float g = DeckHeight(d, X / kCell, Y / kCell) + h;
          const float u0 = (west ? d.x0 : d.x1 - 1) * kCell;
          return Vertex{ x0_ + X, g, y0_ + Y + g, u, v, 0, 1, 0, kMatObject, 0, u0, d.y0 * kCell, u0 + 2 * kCell, end };
        };
        auto face = [&](Vertex a, Vertex b, Vertex c, Vertex e, float nx, float ny, float nz) {
          for (Vertex *p : { &a, &b, &c, &e }) p->nx = nx, p->ny = ny, p->nz = nz;
          Quad(a, b, c, e);
        };
        // The top lies <high> further down in the room than it is drawn.
        const float a = y * kCell, b = std::min(a + kCell, end - high);
        auto top = [&](float X, float Y) { return at(X, high, Y, X, Y); };
        if (b > a) {
          face(top(px, a), top(px, b), top(px + kCell, b), top(px + kCell, a), 0, 1, 0);
          const bool outer = x == d.x0 || x == d.x1, left = west == outer;
          const float X = left ? px : px + kCell, in = left ? 1 : -1, foot = outer ? -6 : 0;
          auto side = [&](float h, float Y) {
            Vertex p = at(X, h, Y, X + in * (1 + (high - h) * 0.75f), Y);
            p.y = DeckHeight(d, X / kCell, Y / kCell) + h, p.z = y0_ + Y + DeckHeight(d, X / kCell, Y / kCell) + high;
            return p;
          };
          face(side(high, a), side(foot, a), side(foot, b), side(high, b), -in, 0, 0);
        }
        if (y == d.parapet) {
          auto front = [&](float X, float h) {
            Vertex p = at(X, h, end, X, end - h);
            p.z = y0_ + end + DeckHeight(d, X / kCell, end / kCell);
            return p;
          };
          face(front(px, high), front(px, 0), front(px + kCell, 0), front(px + kCell, high), 0, 0, 1);
        }
      }
      for (int k = 0; k < 4; k++) {
        int vx = x + ox[k], vy = y + oy[k];
        float g = DeckHeight(d, (float)vx, (float)vy), px = x * kCell, py = y * kCell;
        q[k] = { x0_ + vx * kCell, g, y0_ + vy * kCell + g, vx * kCell, vy * kCell, 0, 1, 0, kMatGround, 0, px, py, px + kCell, py + kCell };
        if (parapet) {  // below it the paving goes on
          const float by = (west ? 4 : -3) * kCell;
          q[k].u += by, q[k].u0 += by, q[k].u1 += by;
        }
        if (plain) q[k].u = q[k].u0 = plain_[i] % w_ * kCell + 0.5f, q[k].v = q[k].v0 = plain_[i] / w_ * kCell + 0.5f, q[k].u1 = q[k].u + 1, q[k].v1 = q[k].v + 1;
      }
      Quad(q[0], q[1], q[2], q[3]);
    }
  }
}

// A cell of a bridge made of planks and ropes. The drawing repeats every cell: a rope with a second one below it
// on either side, both seen from the front, and between them the planks.
void Terrain::EmitHangingBridge(const Hd2dScene &s, const Deck &d, int x, int y) {
  const int t = s.words[I(x, y)] & 0x3ff;
  const float g = DeckHeight(d, x + 0.5f, y + 0.5f), X = x * kCell, Y = y * kCell;
  const bool far_top = t >= 0x104 && t <= 0x106, far_low = t >= 0x10d && t <= 0x10f, near_top = t >= 0x114 && t <= 0x116, near_low = t == 0x124 || t == 0x125 || t == 0x135;
  const bool gone = t == 0x1ee || t == 0x1ff;  // nothing but the abyss
  if (gone) return;
  auto flat = [&](float x0, float x1, float y0, float y1, float h, float u, float v) {  // u, v: where the drawing of its upper left corner is
    Vertex q[4];
    for (int k = 0; k < 4; k++) {
      const float px = k > 1 ? x1 : x0, py = k == 1 || k == 2 ? y1 : y0;
      q[k] = { x0_ + px, g + h, y0_ + py + g, u + px - x0, v + py - y0, 0, 1, 0, kMatGround, 0, u, v, u + x1 - x0, v + y1 - y0 };
    }
    Quad(q[0], q[1], q[2], q[3]);
  };
  // Something of the ropes: columns and rows of the drawing, standing at row foot.
  auto rope = [&](float x0, float x1, float row0, float row1, float foot, float deep) {
    const float z = y0_ + Y + foot + g, top = g + foot - row0, low = g + foot - row1;
    EmitBox(x0_ + X + x0, x0_ + X + x1, z - deep, z, low, top, X + x0, Y + row0, Y + row0 + std::min(1.0f, row1 - row0), Y + row1);
  };
  if (far_top) {
    rope(2, 5, 0, 1, 12, 1.6f), rope(0, 8, 1, 3, 12, 1.4f), rope(3, 4, 3, 8, 12, 0.8f);
    return;
  }
  if (far_low) rope(3, 4, 0, 2, 4, 0.8f), rope(0, 8, 2, 3, 4, 1), rope(0, 1, 3, 4, 4, 1), rope(6, 8, 3, 4, 4, 1);
  if (near_top) rope(2, 5, 2, 3, 10, 1.6f), rope(0, 8, 3, 5, 10, 1.4f), rope(3, 4, 5, 8, 10, 0.8f);
  if (near_low) rope(1, 7, 0, 1, 2, 1), rope(0, 1, 1, 2, 2, 1), rope(7, 8, 1, 2, 2, 1);
  const bool log = t == 0x188 || t == 0x198;
  if (!far_low && !near_top && !near_low && !log && !(t >= 0x11d && t <= 0x11f)) {
    flat(X, X + kCell, Y, Y + kCell, 0, X, Y);
    return;
  }
  // The planks. Where a rope is drawn over them they look like those in the middle.
  int like = I(x, y);
  for (int k = 0; k < (d.y1 - d.y0 + 1) * (d.x1 - d.x0 + 1) && (log || far_low || near_top || near_low); k++) {
    const int wide = d.x1 - d.x0 + 1, cx = d.x0 + (x - d.x0 + k / (d.y1 - d.y0 + 1)) % wide, cy = d.y0 + k % (d.y1 - d.y0 + 1), c = s.words[I(cx, cy)] & 0x3ff;
    if (c < 0x11d || c > 0x11f) continue;
    like = I(cx, cy);
    break;
  }
  const float u = like % w_ * kCell, v = like / w_ * kCell;
  if (near_low) {
    flat(X + 1, X + 6, Y, Y + 2, 0, u + 1, v), flat(X + 1, X + 6, Y + 2, Y + kCell, 0, X + 1, Y + 2);
    EmitBox(x0_ + X + 1, x0_ + X + 6, y0_ + Y + 7 + g, y0_ + Y + 8 + g, g - 2, g, X + 1, Y + 7, Y + 7.5f, Y + 8);
  } else {
    flat(X + 1, X + 6, Y, Y + kCell, 0, u + 1, v);
  }
}

void Terrain::FindEveningLights(const Hd2dScene &s) {
  // The wooden doors of houses have an opening in the shape of a heart, some houses have windows.
  auto word = [&](int x, int y) { return s.words[I(x, y)] & 0x3ff; };
  for (int y = 1; y + 3 < h_; y++)
    for (int x = 1; x + 1 < w_; x++) {
      const bool door = word(x, y) == 0xe9 && word(x + 1, y) == 0xe9 && word(x, y + 1) == 0xf9, window = word(x, y) == 0xc9 && word(x, y + 1) == 0xd9;
      if (!door && !window) continue;
      const float px = x0_ + x * 8 + (door ? 8.0f : 4.0f), foot = y0_ + y * 8 + 16.0f, g = GroundAt(px, foot + 4);
      fires_.push_back({ px, g + (door ? 10 : 6), foot + g, door ? kDoorLight : kWindowLight });
    }
}

// The front of a house ends in a bevelled corner, which must not be repeated along its sides. Each kind of front
// also has a plain piece of wall, 16 pixels wide, which other houses show. It goes below the map in the texture.
void Terrain::FindSideWalls(const Hd2dScene &s) {
  side_walls_.clear();
  static const uint16_t kPlaster[] = { 0x0d7, 0x0f7, 0x0d8, 0x0d9, 0x0da }, kBricks[] = { 0x120, 0x123, 0x0d6 }, kStones[] = { 0x113, 0x114 };
  static const uint16_t kWalls[3][2][2] = { { { 0x40ca, 0x00ca }, { 0x40da, 0x00da } }, { { 0x0111, 0x0111 }, { 0x0123, 0x0123 } }, { { 0x0104, 0x4104 }, { 0x0114, 0x4114 } } };
  auto among = [](int t, const auto &list) { return std::find(std::begin(list), std::end(list), t) != std::end(list); };
  std::map<std::array<int, 4>, int> known;  // wall, colours, look, eaves -> its place
  int first = 0, used = 0;
  for (int i = 0; i < w_ * h_; i++) {
    if (!raised_[i] || face_row_[i] != i / w_ || i < 3 * w_ || face_count_[i] != 3 || kind_[i - 3 * w_] != kRoof) continue;
    const int t = s.words[i] & 0x3ff, wall = among(t, kPlaster) ? 0 : among(t, kBricks) ? 1 : among(t, kStones) ? 2 : -1;
    if (wall < 0) continue;
    // The end of the eaves is bevelled as well, the cell beside it is not.
    int eaves = s.words[i - 2 * w_];
    const int e = eaves & 0x3ff;
    if (e == 0x0f0 || e == 0x0f4) eaves = (eaves & 0x3c00) | (e + 1);
    if (e == 0x062) eaves = (eaves & 0x3c00) | 0x063;
    const std::array<int, 4> key = { wall, s.words[i] >> 10 & 7, s.look[i], eaves };
    auto it = known.find(key);
    if (it == known.end()) {
      if (used % (w_ / 2) == 0) first = (int)spare_.size() / w_, spare_.resize((first + 3) * w_, SpareCell{ 0, 0, SpareCell::kEmpty });
      const int x = used++ % (w_ / 2) * 2;
      for (int c = 0; c < 6; c++) {
        const uint16_t word = c < 2 ? eaves ^ (wall == 2 && c ? 0x4000 : 0) : kWalls[wall][c / 2 - 1][c & 1] | key[1] << 10;
        spare_[(first + c / 2) * w_ + x + (c & 1)] = { word, (uint8_t)s.look[i], SpareCell::kWhole };
      }
      it = known.insert({ key, (h_ + first) * w_ + x }).first;
    }
    side_walls_[i] = it->second;
  }
}

void Terrain::EmitObjects() {
  auto canopy_normal = [&](int vx, int vy, Vertex &v) {
    auto d = [&](int x, int y) { return dome_[V(std::min(std::max(x, 0), w_), std::min(std::max(y, 0), h_))]; };
    float dx = (d(vx + 1, vy) - d(vx - 1, vy)) / (2 * kCell);
    float dy = (d(vx, vy - 1) - d(vx, vy + 1)) / (2 * kCell);
    float len = std::sqrt(dx * dx + 1 + dy * dy);
    v.nx = -dx / len, v.ny = 1 / len, v.nz = dy / len;
  };

  row_start_[1].push_back((int)verts_.size());
  row_start_[2].clear();
  for (int y = 0; y < h_; y++) {
    row_start_[2].push_back((int)verts_.size());
    for (const BigTree &t : trees_)
      if (std::min(std::max(t.y + (t.kind == kBigTree || t.kind == kOpenTree ? 6 : t.kind == kHollowStump ? 4 : 2), 0), h_ - 1) == y) EmitBigTree(t);
    for (const Crown &t : crowns_)
      if ((int)(t.z / kCell) == y) EmitCrown(t, crown_art_);
    for (const Log &t : logs_) EmitLog(t, y);
    for (const RibCage &t : rib_cages_) EmitRibs(t, y);
    if (porch_ >= 0 && porch_ / w_ + 5 == y) EmitPorch(porch_ % w_, porch_ / w_);
    for (const Skull &t : skulls_)
      if (std::min(t.y + 2, h_ - 1) == y) EmitSkull(t);
    for (int x = 0; x < w_; x++) {
      int i = I(x, y);
      if (grass_[i]) blades_[i] = (int)verts_.size(), EmitGrass(x, y, grass_[i] - 1);
      if (litter_[i]) EmitLitter(x, y, litter_[i]);
      if (!raised_[i]) continue;
      if (ruin_[i] == 1 || ruin_[i] == 2) EmitRuin(x, y);
      if (maze_[i]) EmitMaze(x, y);
      if (stone_[i]) {
        const int first = (int)verts_.size();
        if (stone_[i] == kSmallStoneShape || stone_[i] == kBigStoneShape) EmitStone(x, y, stone_[i]);
        else if (stone_[i] != kStonePart) EmitProp(x, y, stone_[i]);
        if (const int size = LooseSize(stone_[i])) {
          stone_first_[i] = first, stone_end_[i] = (int)verts_.size();
          for (int k = 0; k < size * size; k++)
            if (x + k % size < w_ && y + k / size < h_) stone_at_[I(x + k % size, y + k / size)] = i;
        }
        continue;
      }
      const Corners &c = corner_[i];
      float xl = x0_ + x * kCell, xr = xl + kCell, yn = y0_ + y * kCell, ys = yn + kCell;
      float u = x * kCell, v = y * kCell;
      Vertex q[4] = {
        { xl, c.nw, yn + c.nw, u, v, 0, 0, 0, kMatObject, 0, 0, 0, 0, 0 },
        { xl, c.sw, ys + c.sw, u, v + kCell, 0, 0, 0, kMatObject, 0, 0, 0, 0, 0 },
        { xr, c.se, ys + c.se, u + kCell, v + kCell, 0, 0, 0, kMatObject, 0, 0, 0, 0, 0 },
        { xr, c.ne, yn + c.ne, u + kCell, v, 0, 0, 0, kMatObject, 0, 0, 0, 0, 0 },
      };
      // flat normal from the two diagonals
      float ax = q[2].x - q[0].x, ay = q[2].y - q[0].y, az = q[2].z - q[0].z;
      float bx = q[1].x - q[3].x, by = q[1].y - q[3].y, bz = q[1].z - q[3].z;
      float nx = by * az - bz * ay, ny = bz * ax - bx * az, nz = bx * ay - by * ax;
      float len = std::sqrt(nx * nx + ny * ny + nz * nz);
      if (len < 1e-4f) nx = 0, ny = 1, nz = 0, len = 1;
      if (ny < 0 || (ny < 0.01f * len && nz < 0)) len = -len;
      for (Vertex &p : q) p.nx = nx / len, p.ny = ny / len, p.nz = nz / len;
      bool face = face_row_[i] - y < face_count_[i];
      if (kind_[i] == kCanopy && !face) {
        canopy_normal(x, y, q[0]), canopy_normal(x, y + 1, q[1]);
        canopy_normal(x + 1, y + 1, q[2]), canopy_normal(x + 1, y, q[3]);
      }
      if (card_[i]) {
        float up = std::max((face_row_[i] - y) * kCell, 0.001f);
        q[0].lean = q[3].lean = up + kCell, q[1].lean = q[2].lean = up;
      }
      for (Vertex &p : q) p.u0 = u, p.v0 = v, p.u1 = u + kCell, p.v1 = v + kCell;
      if (kind_[i] == kTop && !face && !card_[i])  // see-through pixels on a hedge are leaves, not holes
        for (Vertex &p : q) p.material = kMatGround;
      if (kind_[i] == kRoof && !face && !card_[i] && std::fabs(c.nw + c.se - c.sw - c.ne) > 0.01f) {
        // The edge of a hipped roof runs across this cell, from its highest to its lowest corner. Each half gets its own
        // light, or the shaded side would end in steps of whole cells.
        const int k = std::fabs(c.nw - c.se) >= std::fabs(c.sw - c.ne) ? 0 : 1;
        for (int half = 0; half < 2; half++) {
          Vertex t[3] = { q[k], q[k + 1 + half], q[(k + 2 + half) % 4] };
          const float ex = t[1].x - t[0].x, ey = t[1].y - t[0].y, ez = t[1].z - t[0].z, fx = t[2].x - t[0].x, fy = t[2].y - t[0].y, fz = t[2].z - t[0].z;
          float mx = ey * fz - ez * fy, my = ez * fx - ex * fz, mz = ex * fy - ey * fx;
          const float size = std::max(std::sqrt(mx * mx + my * my + mz * mz), 1e-4f) * (my < 0 ? -1 : 1);
          for (Vertex &p : t) p.nx = mx / size, p.ny = my / size, p.nz = mz / size, verts_.push_back(p);
        }
      } else {
        Quad(q[0], q[1], q[2], q[3]);
      }

      // Side walls, papered with the front wall next to the corner.
      if (face || kind_[i] == kCanopy) continue;
      if (YardBack(i) && from_[i] / 512 == 423) {  // its front, of the same stones as the sides
        const float tu = (yard_ % w_ + (x & 1)) * kCell, tv1 = (yard_ / w_ + 1) * kCell + 4, tv0 = tv1 - kCell;
        Vertex f[4] = {
          { xl, c.sw, ys + c.sw, tu, tv0, 0, 0, 1, kMatObject, 0, 0, 0, 0, 0 },
          { xl, c.sw - kCell, ys + c.sw, tu, tv1, 0, 0, 1, kMatObject, 0, 0, 0, 0, 0 },
          { xr, c.se - kCell, ys + c.se, tu + kCell, tv1, 0, 0, 1, kMatObject, 0, 0, 0, 0, 0 },
          { xr, c.se, ys + c.se, tu + kCell, tv0, 0, 0, 1, kMatObject, 0, 0, 0, 0, 0 },
        };
        for (Vertex &p : f) p.u0 = tu, p.v0 = tv0, p.u1 = tu + kCell, p.v1 = tv1;
        Quad(f[0], f[1], f[2], f[3]);
      }
      for (int side = -1; side <= 1; side += 2) {
        int nx2 = x + side;
        if (nx2 < 0 || nx2 >= w_) continue;
        int j = I(nx2, y);
        float hn = side < 0 ? c.nw : c.ne, hs = side < 0 ? c.sw : c.se;
        if (raised_[j] && face_row_[j] - y >= face_count_[j]) {
          const Corners &o = corner_[j];
          if (std::max(side < 0 ? o.ne : o.nw, side < 0 ? o.se : o.sw) > std::max(hn, hs) - 2) continue;
        }
        int cx = side < 0 ? x : x + 1;
        float wall = face_count_[i] * kCell;
        int inner = I(x - side, face_row_[i]);
        int tx = x - side >= 0 && x - side < w_ && kind_[inner] == kFace ? x - side : x;
        float tu = tx * kCell, tv1 = (face_row_[i] + 1) * kCell, tv0 = tv1 - wall;
        float gn = ground_[V(cx, y)], gs = ground_[V(cx, y + 1)];
        float px = x0_ + cx * kCell;
        float zn = yn + hn, zs = ys + hs;
        Vertex s0 = { px, hn, zn, tu, tv0, (float)side, 0, 0, kMatObject, 0, 0, 0, 0, 0 };
        Vertex s1 = { px, std::min(gn, hn), zn, tu, tv1, (float)side, 0, 0, kMatObject, 0, 0, 0, 0, 0 };
        Vertex s2 = { px, std::min(gs, hs), zs, tu + kCell, tv1, (float)side, 0, 0, kMatObject, 0, 0, 0, 0, 0 };
        Vertex s3 = { px, hs, zs, tu + kCell, tv0, (float)side, 0, 0, kMatObject, 0, 0, 0, 0, 0 };
        if (yard_ >= 0 && from_[i] >= 418 * 512 && from_[i] < 447 * 512 && from_[i] % 512 >= 26 && from_[i] % 512 < 50) {  // plain stones, not the ragged corner
          tu = (yard_ % w_ + (y & 1)) * kCell, tv1 = (yard_ / w_ + 1) * kCell + 4, tv0 = tv1 - wall;
          s0.u = s1.u = tu, s2.u = s3.u = tu + kCell, s0.v = s3.v = tv0, s1.v = s2.v = tv1;
        }
        if (hut_ >= 0 && plank_ >= 0 && patch_[i] == hut_) {  // its corners are drawn with holes. The roof juts out, the walls below it are made of planks
          tu = plank_ % w_ * kCell + 3, tv0 = plank_ / w_ * kCell;
          for (int half = 0; half < 2; half++)
            for (int k = 0; k < face_count_[i]; k++) {
              auto part = [&](float along, float u, int row) {
                Vertex p = s0;
                const float high = s0.y + (s3.y - s0.y) * along - 1, low = s1.y + (s2.y - s1.y) * along;
                p.x -= side * 11, p.z += (s3.z - s0.z) * along, p.y = high + (low - high) * row / face_count_[i];
                p.u = tu + u, p.v = tv0 + (row - k) * kCell, p.u0 = tu, p.v0 = tv0, p.u1 = tu + 4, p.v1 = tv0 + kCell;
                return p;
              };
              const float from = half * 0.5f;
              Quad(part(from, 0, k), part(from, 0, k + 1), part(from + 0.5f, 4, k + 1), part(from + 0.5f, 4, k));
            }
          continue;
        }
        if (const auto plain = side_walls_.find(I(x, face_row_[i])); plain != side_walls_.end() && kind_[i] == kRoof) {
          tu = (plain->second % w_ + (y & 1)) * kCell, tv0 = plain->second / w_ * kCell, tv1 = tv0 + wall;
          s0.u = s1.u = tu, s2.u = s3.u = tu + kCell, s0.v = s3.v = tv0, s1.v = s2.v = tv1;
        }
        for (Vertex *p : { &s0, &s1, &s2, &s3 }) p->u0 = tu, p->v0 = tv0, p->u1 = tu + kCell, p->v1 = tv1;
        // The fronts of plaster have a bevelled foot, but only at a corner without a drawn shadow. The side gets the same one, and a slant closes the gap.
        const int foot = s_words_[I(x, face_row_[i])] & 0x3ff;
        if (!dark_ && y == face_row_[i] - face_count_[i] && foot == 0x0d7 && side_walls_.count(I(x, face_row_[i]))) {
          const float kBevel = 7.5f;
          s2.y += kBevel, s2.v -= kBevel;
          Vertex a = s2, b = s2, d = s1;
          b.x -= side * kBevel, b.y -= kBevel, b.z -= 0.2f, b.v += kBevel, b.u = tu + 0.5f;
          d.z = s2.z - kCell, d.u = tu + 7.5f, a.u = tu + 4;
          for (Vertex *p : { &a, &b, &d }) p->nx = side * 0.6f, p->ny = 0.55f, p->nz = 0.6f;
          verts_.push_back(a), verts_.push_back(d), verts_.push_back(b);
        }
        Quad(s0, s1, s2, s3);
      }
    }
  }
}

// The ramps out of the stone heads in the desert fall evenly. An overhanging step would hide who stands on it.
// Corners of rock whose drawing leaves no doubt, but which the general rules get wrong.
void Terrain::FixCorners(const Hd2dScene &s) {
  const int ox = x0_ / kCell, oy = y0_ / kCell;
  auto inside = [&](int x, int y) { return x >= ox && y >= oy && x <= ox + w_ && y <= oy + h_; };
  auto at = [&](int x, int y) -> float & { return ground_[V(x - ox, y - oy)]; };
  // All points between two others of the same row or column lie on the line between them.
  auto row = [&](int y, int xa, int xb) {
    if (inside(xa, y) && inside(xb, y))
      for (int x = xa + 1; x < xb; x++) at(x, y) = at(xa, y) + (at(xb, y) - at(xa, y)) * (x - xa) / (xb - xa);
  };
  auto column = [&](int x, int ya, int yb) {
    if (inside(x, ya) && inside(x, yb))
      for (int y = ya + 1; y < yb; y++) at(x, y) = at(x, ya) + (at(x, yb) - at(x, ya)) * (y - ya) / (yb - ya);
  };
  if (s.dark_world) {
    if (!inside(262, 0) || !inside(270, 16)) return;
    // North of the bridge to Ganon's Tower: the light rim along the sky lies as high as the ground behind it.
    static const int kRim[] = { 266, 266, 266, 266, 266, 266, 266, 265, 264, 264, 264, 264, 264, 264, 264 };  // its first point in each row
    const float high = at(270, 12), sky = at(262, 5);
    for (int y = 0; y < 15; y++) {
      for (int x = kRim[y]; x < 270; x++) at(x, y) = high;
      if (y < 10) at(kRim[y] - 1, y) = y < 9 ? sky : (sky + high) / 2;
    }
    return;
  }
  if (inside(300, 40) && inside(330, 92)) {  // Death Mountain, east of the field with the warp
    for (int y = 50; y <= 56; y++) row(y, 304, 315);
    for (int x = 305; x < 315; x++) {
      const float h = at(304, 56) + (at(315, 55) - at(304, 56)) * (x - 304) / 11;
      for (int y = 56; y <= 66 - (x - 304); y++) at(x, y) = h;
      column(x, 66 - (x - 304), 78);
    }
  }
  if (inside(384, 280) && inside(400, 294)) {  // the inner corner west of the stairs of the Eastern Palace
    for (int y = 283; y <= 294; y++) {
      const int edge = std::min(390 + (y - 283) / 3, 393);
      for (int x = edge; x < 397; x++) at(x, y) = at(397, y);
      const float h = 40 - 3.0f * (y - 283);
      for (int x = 385; x < edge; x++) at(x, y) = h + (at(edge, y) - h) * (x - 385) / (edge - 385);
    }
  }
}

// Death Mountain, above the long ladder: this wall is no cliff with the sky on top of it, but a low barrier.
// Only this one. The other rims along the sky stay as flat as the plain (wish of the user).
void Terrain::RaiseRims(const Hd2dScene &s) {
  sky_.assign(w_ * h_, 0);
  if (s.dark_world) return;
  const int x0 = 200 - x0_ / kCell, x1 = 218 - x0_ / kCell, y = 36 - y0_ / kCell;  // its first and last column, its upper row
  if (x0 < 0 || x1 > w_ || y < 8 || y + 3 > h_ || (s.words[I(x0, y)] & 0x3ff) != 0x144) return;
  for (int x = x0; x <= x1; x++) {
    const float low = ground_[V(x, y + 3)];
    ground_[V(x, y)] = low + 11, ground_[V(x, y + 1)] = low + 7, ground_[V(x, y + 2)] = low;
  }
  for (int cy = y - 8; cy < y; cy++)
    for (int x = x0 - 2; x < x1 + 2; x++) {
      const int t = s.words[I(x, cy)] & 0x3ff;
      if (x >= 0 && x < w_ && (t == 0x16f || (t >= 0x1c5 && t <= 0x1df))) sky_[I(x, cy)] = 1;
    }
}

// The broad stairs of the Eastern Palace are straight ramps, whatever the rock beside them does.
void Terrain::StraightenStairs() {
  auto step = [&](int x, int y) { return x >= 0 && y >= 0 && x < w_ && y < h_ && kind_[I(x, y)] == kStairs && from_[I(x, y)] >= 0 && from_[I(x, y)] % 512 >= 384 && from_[I(x, y)] / 512 >= 192 && from_[I(x, y)] / 512 < 320; };
  std::vector<uint8_t> seen(w_ * h_, 0);
  for (int y = 0; y < h_; y++) {
    for (int x = 0; x < w_; x++) {
      if (!step(x, y) || seen[I(x, y)]) continue;
      int left = x, right = x, top = y, bottom = y;
      std::vector<int> queue(1, I(x, y));
      seen[I(x, y)] = 1;
      for (size_t q = 0; q < queue.size(); q++) {
        const int cx = queue[q] % w_, cy = queue[q] / w_;
        left = std::min(left, cx), right = std::max(right, cx), top = std::min(top, cy), bottom = std::max(bottom, cy);
        for (int k = 0; k < 4; k++) {
          const int nx = cx + (k == 0) - (k == 1), ny = cy + (k == 2) - (k == 3);
          if (step(nx, ny) && !seen[I(nx, ny)]) seen[I(nx, ny)] = 1, queue.push_back(I(nx, ny));
        }
      }
      if (right - left < 5 || bottom - top < 4 || (int)queue.size() * 10 < (right - left + 1) * (bottom - top + 1) * 8) continue;
      const float high = ground_[V((left + right + 1) / 2, top)], low = ground_[V((left + right + 1) / 2, bottom + 1)];
      for (int cy = top; cy <= bottom + 1; cy++)
        for (int cx = left; cx <= right + 1; cx++) ground_[V(cx, cy)] = high + (low - high) * (cy - top) / (bottom + 1 - top);
      for (int c : queue) cell_h_[c] = high + (low - high) * (c / w_ - top + 0.5f) / (bottom + 1 - top);
    }
  }
}

void Terrain::LevelRamps() {
  if (yard_ < 0) return;
  static const int kRamps[2][3] = { { 36, 409, 419 }, { 16, 408, 414 } };  // column, first and last row
  const int ox = yard_ % w_ - 30, oy = yard_ / w_ - 445;
  for (const auto &t : kRamps) {
    for (int x = t[0] + ox; x <= t[0] + 4 + ox; x++) {
      const int y0 = t[1] + oy, y1 = t[2] + oy;
      if (x < 0 || x > w_ || y0 < 0 || y1 > h_) continue;
      const float a = ground_[V(x, y0)], b = ground_[V(x, y1)];
      for (int y = y0 + 1; y < y1; y++) ground_[V(x, y)] = a + (b - a) * (y - y0) / (y1 - y0);
    }
  }
}

// Grass gets mown, bushes burst, stones get lifted, holes get dug: only that is changed, for a new Build takes several frames.
// False if more than that has happened.
bool Terrain::Clear(const Hd2dScene &s, std::vector<std::pair<int, int>> *changed) {
  const int n = w_ * h_;
  if (room_ != (s.indoors != 0) || s.w != w_ || s.h != h_ || s.x0 != x0_ || s.y0 != y0_ || (int)seen_words_.size() != n) return refused_ = 1, false;
  if (room_) return ClearRoom(s, changed);
  auto flat = [](uint8_t a) { return a == 0 || a == 0x48; };
  std::vector<int> cut, stones;
  for (int i = 0; i < n; i++) {
    if (s.words[i] == seen_words_[i] && s.attr[i] == seen_attr_[i]) continue;
    if (cut.size() >= 64 || !flat(s.attr[i])) return refused_ = 2, false;  // e.g. a hidden stairwell
    cut.push_back(i);
    if (grass_[i]) continue;
    if (floor_first_[i] < 0 || (s.words[i] & 0x3ff) == 0x1e3) return refused_ = 3, false;
    if (litter_[i]) return refused_ = 9, false;
    if (!raised_[i]) {  // a hole in the open ground
      if (!flat(seen_attr_[i]) || !flat(attr_[i])) return refused_ = 4, false;
      continue;
    }
    const int c = stone_at_[i];
    if (!stone_[i] || c < 0 || stone_first_[c] < 0) return refused_ = 5, false;
    const int size = LooseSize(stone_[c]), dx = i % w_ - c % w_, dy = i / w_ - c / w_;
    if (dx < 0 || dy < 0 || dx >= size || dy >= size) return refused_ = 6, false;
    if (std::find(stones.begin(), stones.end(), c) == stones.end()) stones.push_back(c);
  }
  if (cut.empty()) return refused_ = 7, false;
  for (int c : stones) {  // all of it has to be gone
    const int size = LooseSize(stone_[c]);
    for (int k = 0; k < size * size; k++)
      if (c % w_ + size > w_ || c / w_ + size > h_ || std::find(cut.begin(), cut.end(), c + k / size * w_ + k % size) == cut.end()) return refused_ = 8, false;
  }
  auto remove = [&](int first, int end) {
    for (int k = first; k < end; k++) verts_[k] = verts_[first];  // no area, nothing to see
    if (end > first) changed->push_back({ first, end });
  };
  for (int c : stones) remove(stone_first_[c], stone_end_[c]), stone_first_[c] = -1;
  for (int i : cut) {
    if (grass_[i]) {
      remove(blades_[i], std::min(blades_[i] + kBladeVertices, (int)verts_.size()));
    } else if (raised_[i]) {  // now one sees the floor as it is drawn
      const int first = floor_first_[i];
      const float u = i % w_ * kCell, v = i / w_ * kCell;
      for (int k = first; k < first + 6; k++) {
        Vertex &p = verts_[k];
        p.u = p.x - x0_, p.v = p.z - p.y - y0_, p.u0 = u, p.v0 = v, p.u1 = u + kCell, p.v1 = v + kCell;
      }
      changed->push_back({ first, first + 6 });
      raised_[i] = 0, stone_[i] = kNoShape, plain_[i] = -1, kind_[i] = kFlat;
    }
    grass_[i] = 0, attr_[i] = s.attr[i], seen_words_[i] = s.words[i], seen_attr_[i] = s.attr[i];
  }
  return true;
}

bool Terrain::Same(const Hd2dScene &s) const {
  const size_t n = (size_t)w_ * h_;
  return BuiltFor(s.x0, s.y0, s.w, s.dark_world) && !s.indoors && !s.grove && !s.falls && !falls_ && seen_words_.size() == n &&
         std::equal(seen_words_.begin(), seen_words_.end(), s.words) && std::equal(seen_attr_.begin(), seen_attr_.end(), s.attr) && std::equal(seen_look_.begin(), seen_look_.end(), s.look);
}

void Terrain::Build(const Hd2dScene &s) {
  // The camp under the bridge is a hollow with walls all around, as a cave is. So it is built as a room: floor and
  // walls are one height map that lies on the drawing.
  if (s.camp && !s.indoors) {
    static Hd2dScene r;
    r = s, r.indoors = true, r.num_rooms = 1;
    Hd2dRoom &room = r.rooms[0];
    memset(&room, 0, sizeof(room));
    // Its 64 x 64 cells with the one screen of the camp in their middle.
    room.x = kHd2dMargin + 32 - 16, room.y = kHd2dMargin - 16, room.number = 0x181;
    static uint16_t words[64 * 64];
    static uint8_t attr[64 * 64];
    for (int y = 0; y < 64; y++)
      memcpy(&words[y * 64], &r.words[(room.y + y) * r.w + room.x], 128), memcpy(&attr[y * 64], &r.attr[(room.y + y) * r.w + room.x], 64);
    // The posts in the water west of the camp lie flat, as they do out on the rivers.
    for (int y = 16 + 12; y < 16 + 26; y++)
      for (int x = 16 - 4; x < 16 + 4; x++)
        if (attr[y * 64 + x] == 2) attr[y * 64 + x] = r.attr[(room.y + y) * r.w + room.x + x] = 8;
    // Where the piers, the tent and the wood of the fire stand is level ground, they are built on it as things of
    // their own. The screen begins 16 cells into the room.
    static const int kStanding[][4] = { { 6, 4, 10, 8 }, { 22, 4, 26, 8 }, { 12, 4, 16, 8 }, { 18, 8, 20, 10 } };
    for (const auto &k : kStanding)
      for (int y = 16 + k[1]; y < 16 + k[3]; y++)
        for (int x = 16 + k[0]; x < 16 + k[2]; x++) attr[y * 64 + x] = r.attr[(room.y + y) * r.w + room.x + x] = 0;
    room.group = room.group2 = Hd2dRoom_Group(words, attr, room.low, 32, 30, 40);
    return Build(r);
  }
  w_ = s.w, h_ = s.h, x0_ = s.x0, y0_ = s.y0, dark_ = s.dark_world != 0, falls_ = s.falls;
  feet_.clear();
  const int n = w_ * h_;
  verts_.clear(), fires_.clear(), leaves_ = false, lintels_.clear();
  room_ = s.indoors;
  if (room_) {
    seen_words_.assign(s.words, s.words + n), seen_attr_.assign(s.attr, s.attr + n);
    const uint8_t *rooms = (const uint8_t *)s.rooms;
    seen_rooms_.assign(rooms, rooms + sizeof(Hd2dRoom) * s.num_rooms);
    return BuildRoom(s);
  }
  seen_look_.assign(s.look, s.look + n);
  litter_.assign(n, 0);
  if (s.grove) return grass_.assign(n, 0), seen_words_.clear(), BuildGrove(s);
  grass_.assign(n, 0), blades_.assign(n, 0), stone_at_.assign(n, -1), stone_first_.assign(n, -1), stone_end_.assign(n, -1), floor_first_.assign(n, -1);
  seen_words_.assign(s.words, s.words + n), seen_attr_.assign(s.attr, s.attr + n);
  for (int i = 0; i < n; i++)
    if (s.attr[i] == 0x40 && (s.words[i] & 0x3ee) == 0x18c) grass_[i] = 1 + (s.words[i] & 1) + (s.words[i] >> 3 & 2);
  Classify(s);
  SolveGround(s);
  if (!s.open_world) RaiseBorderWall();
  FindBanks(s);
  FindSlabs(s);
  BuildPyramid(s);
  BuildCastle(s);
  LevelTowers(s);
  LevelRamps();
  StraightenStairs();
  FixCorners(s);
  RaiseRims(s);
  BuildCanopyDomes();
  MeasurePatches();
  corner_.assign(n, Corners{ 0, 0, 0, 0 });
  raised_.assign(n, 0);
  card_.assign(n, 0), stone_.assign(w_ * h_, 0);
  face_row_.assign(n, 0);
  face_count_.assign(n, 0);
  for (int x = 0; x < w_; x++)
    BuildColumn(x);
  for (int i = 0; i < n && yard_ >= 0; i++) {  // as high as the wall on the other sides
    if (!YardBack(i)) continue;
    const int x = i % w_, y = i / w_, foot = y + 424 - from_[i] / 512;
    if (foot >= h_) continue;
    const float high = ground_[V(x, foot)] + kCell;
    kind_[i] = kTop, patch_[i] = -1, raised_[i] = 1, card_[i] = 0, face_row_[i] = foot, face_count_[i] = 1;
    corner_[i] = { high, high, high, high };
  }
  for (const auto &p : props_)
    raised_[p.first] = 1, stone_[p.first] = p.second;
  FindMaze(s);
  FindBigTrees(s);
  FindLogs(s);
  FindRibs(s);
  FindPorch(s);
  FindSkulls(s);
  FindThickets(s);
  FindForest(s);
  for (int c : tree_cells_) raised_[c] = 1, stone_[c] = kStonePart, plain_[c] = -1;
  for (int c = 0; c < n; c++)
    if (ruin_[c] == 1 || ruin_[c] == 2) {
      const float g = ground_[c / w_ * (w_ + 1) + c % w_];
      raised_[c] = 1, stone_[c] = kStonePart, plain_[c] = -1;
      corner_[c] = { g + 8, ruin_[c] == 1 ? g + 8 : g, ruin_[c] == 1 ? g + 8 : g, g + 8 };
    }
  EmitGround(s);
  FindSideWalls(s);
  s_words_ = s.words;
  EmitObjects();
  FindEveningLights(s);
  row_start_[2].push_back((int)verts_.size());
}

void Terrain::RowsFromFront(int layer, float top, float bottom, std::vector<int> *first, std::vector<int> *count) const {
  const std::vector<int> &start = row_start_[layer];
  const int rows = (int)start.size() - 1, a = std::min(std::max((int)((top - y0_) / kCell), 0), rows), b = std::min(std::max((int)((bottom - y0_) / kCell) + 1, a), rows);
  for (int r = b - 1; r >= a; r--)
    if (start[r + 1] > start[r]) first->push_back(start[r]), count->push_back(start[r + 1] - start[r]);
}

void Terrain::Rows(int layer, float top, float bottom, int *first, int *count) const {
  const std::vector<int> &start = row_start_[layer];
  int rows = (int)start.size() - 1, a = 0, b = rows;
  if (layer != 0) {
    a = std::min(std::max((int)((top - y0_) / kCell), 0), rows);
    b = std::min(std::max((int)((bottom - y0_) / kCell) + 1, a), rows);
  }
  *first = start[a], *count = start[b] - start[a];
}

// The original draws the upper part of every door, of caves and houses too, over the figures. That tells where it begins.
bool Terrain::LintelAt(const Hd2dScene &s, float wx, float wy, Spot *at, float *front) {
  if (ground_.empty() || s.w != w_ || s.h != h_) return false;
  const int a = (int)std::floor((wx - 4 - x0_) / kCell), b = (int)std::floor((wx + 3 - x0_) / kCell);
  int y = (int)std::floor((wy - 1 - y0_) / kCell);
  if (a < 5 || b + 5 >= w_ || y < 12 || y + 8 >= h_) return false;
  auto over = [&](int cy) { return (s.words[I(a, cy)] & 0x2000) && (s.words[I(b, cy)] & 0x2000); };
  auto shut = [&](int x, int cy) {
    const uint8_t t = s.attr[I(x, cy)];
    return (t >= 0x01 && t <= 0x04) || t == 0x26 || t == 0x27 || t == 0x43 || (t >= 0x28 && t <= 0x2f);
  };
  auto between = [&](int cy) {  // open here, with a wall on both sides
    if (shut(a, cy) || shut(b, cy)) return false;
    bool left = false, right = false;
    for (int d = 1; d <= 3; d++) left |= shut(a - d, cy), right |= shut(b + d, cy);
    return left && right;
  };
  int steps = 0;
  if (over(y)) while (over(y + 1) && steps++ < 7) y++;
  else {
    while (!over(y - 1) && steps++ < 6) y--;
    y--;
  }
  if (steps >= 7 || !over(y) || !between(y + 1)) return false;
  for (const auto &p : props_)  // two pillars and their beam in front of the Eastern Palace
    if (p.second == kGate && a >= p.first % w_ && a < p.first % w_ + 12 && y <= p.first / w_ && y >= p.first / w_ - 6) return false;
  // The board that hangs from the wooden gate of a village: the gate stands alone, who walks through comes out behind it.
  if (!room_ && (s.words[I(a, y)] & 0x3ff) == 0x12c && (s.words[I(a, y - 1)] & 0x3ff) == 0x15d) return false;
  int end = y + 1;
  while (end < y + 7 && between(end)) end++;
  if (end < y + 3) return false;  // too low to walk through, like the foot of a waterfall
  if (wy >= y0_ + end * kCell + 13) return false;  // he only walks past it: nobody beside the opening gets that close to the wall
  const int px = (int)std::floor(wx - x0_), row = (y + 1) * 8, key = row * w_ * 8 + px;
  auto known = lintels_.find(key);
  if (known == lintels_.end()) {
    Spot best{ 0, kNothing, 0 };
    const float u = px + 0.4f, v = row - 0.3f;
    for (size_t i = 0; i + 2 < verts_.size(); i += 3) {
      const Vertex &p = verts_[i], &q = verts_[i + 1], &r = verts_[i + 2];
      if (std::fabs(p.x - wx) > 64 || std::fabs(p.u - u) > 64 || std::fabs(p.v - v) > 64) continue;
      const float det = (q.u - p.u) * (r.v - p.v) - (r.u - p.u) * (q.v - p.v);
      if (std::fabs(det) < 0.01f) continue;
      const float f = ((u - p.u) * (r.v - p.v) - (r.u - p.u) * (v - p.v)) / det, g = ((q.u - p.u) * (v - p.v) - (u - p.u) * (q.v - p.v)) / det;
      if (f < -0.01f || g < -0.01f || f + g > 1.01f) continue;
      const Spot place{ p.x + (q.x - p.x) * f + (r.x - p.x) * g, p.y + (q.y - p.y) * f + (r.y - p.y) * g, p.z + (q.z - p.z) * f + (r.z - p.z) * g };
      if (std::fabs(place.x - wx) < 6 && (best.y == kNothing || place.z > best.z)) best = place;
    }
    known = lintels_.insert({ key, best }).first;
    if (getenv("STURZ")) fprintf(stderr, "lintel of %.0f,%.0f: row %d, wall to %d, at %.1f %.1f %.1f, ground %.1f\n", wx, wy, row + y0_, end * 8 + y0_, best.x, best.y, best.z, GroundAt(wx, y0_ + end * kCell + 4));
  }
  *at = known->second;
  if (front) {  // steep rock hangs over the mouth of a cave, walls that were built seldom do
    const float foot = y0_ + end * kCell;
    float z = foot + GroundAt(wx, foot + 4);
    const bool rock = !room_ && kind_[I(a, y)] == kCliff;
    for (float r = y0_ + (y + 1) * kCell; r < foot && rock; r += 2)  // it may bulge in the middle
      for (int side = -8; side <= 8; side += 8) z = std::max(z, r + GroundAt(wx + side, r));
    *front = rock && at->y != kNothing ? std::max(at->z, z) + 4 : at->z > z + 2 && at->y != kNothing ? at->z + 4 : 0;
  }
  return at->y != kNothing;
}

float Terrain::HedgeOver(float wx, float wy) const {
  if (room_ || ground_.empty() || maze_front_ < 0) return kNothing;
  const int x = (int)std::floor((wx - x0_) / kCell), y = (int)std::floor((wy - 4 - y0_) / kCell);
  if (x < 0 || y < 1 || x >= w_ || y >= h_) return kNothing;
  bool in = maze_[I(x, y)] == 1;
  // On the way in he stands between the roots on both sides, which are two cells long.
  for (int k = 1; k < 3 && !in && y - k >= 0 && maze_[I(x, y - k + 1)] == 0; k++) in = maze_[I(x, y - k)] == 1;
  return in ? GroundAt(x0_ + maze_front_ % w_ * kCell + 4, y0_ + maze_front_ / w_ * kCell + 4) + 10.5f : kNothing;
}

bool Terrain::InLog(float wx, float wy) const {
  if (room_ || ground_.empty()) return false;
  for (const Log &t : logs_)
    if (std::fabs(wx - x0_ - t.x * kCell - 24) < 16 && wy < y0_ + t.front * kCell + 20 && wy > y0_ + (t.top - 2) * kCell + 6) return true;
  return false;
}

bool Terrain::LogOver(float wx, float wy, Spot *at) const {
  if (room_ || ground_.empty()) return false;
  for (const Log &t : logs_) {
    const float x = x0_ + t.x * kCell + 24, end = y0_ + t.front * kCell + 20;
    if (!t.closed || std::fabs(wx - x) > 16 || wy > end - 4 || wy < y0_ + t.top * kCell - 72) continue;
    const float g = GroundAt(x, end + 6);
    *at = { x, g + 22, end + g };
    return true;
  }
  return false;
}

Terrain::Way Terrain::DoorAt(float wx, float wy, float *edge) const {
  if (!room_ || ground_.empty()) return kNoDoor;
  int cx = (int)std::floor((wx - x0_) / kCell), cy = (int)std::floor((wy - 6 - y0_) / kCell);
  auto at = [&](int x, int y) { return x >= 0 && y >= 0 && x < w_ && y < h_ ? (int)room_door_[I(x, y)] : 2; };
  // A short doorway at the side: who walks on is inside of the wall behind it.
  bool walled = false;
  if (at(cx, cy) == 3)
    for (int d = 1; d < 7 && !walled; d++)
      for (int k = -1; k <= 1 && !walled; k += 2)
        if (at(cx + d * k, cy) == 1) cx += d * k, walled = true;
  if (at(cx, cy) != 1) {  // on the way to the next room he leaves this one
    if (at(cx, cy) != 2) return kNoDoor;
    int near = 7, nx = 0, ny = 0;
    for (int k = 0; k < 4; k++)
      for (int d = 1; d < near; d++) {
        const int x = cx + d * ((k == 0) - (k == 1)), y = cy + d * ((k == 2) - (k == 3));
        if (at(x, y) == 1) near = d, nx = x, ny = y;
      }
    if (near == 7) return kNoDoor;
    cx = nx, cy = ny;
  }
  int a = cx, b = cx, up = cy, down = cy;
  while (at(a - 1, cy) == 1) a--;
  while (at(b + 1, cy) == 1) b++;
  while (at(cx, up - 1) == 1) up--;
  while (at(cx, down + 1) == 1) down++;
  if (std::max(b - a, down - up) < 1) return kNoDoor;
  // At one end is the room.
  auto open = [&](int x, int y) { return at(x, y) == 0 && attr_[I(x, y)] != 1; };
  // A doorway in a slope can be as deep as it is wide: then the side of the room tells which way it leads.
  const bool square = b - a == down - up && (open(a - 1, cy) || open(b + 1, cy)) && !open(cx, up - 1) && !open(cx, down + 1);
  if (b - a > down - up || square) {
    const bool west = open(a - 1, cy), east = open(b + 1, cy);
    if (!west && !east) return kNoDoor;
    const bool left = east && (!west || b - cx <= cx - a);
    *edge = x0_ + (left ? b + 1 : a) * kCell;
    return left ? kWest : kEast;
  }
  if (walled) return kNoDoor;
  if (down - up < 7 && open(cx, down + 1)) return *edge = y0_ + (down + 1) * kCell, kNorth;
  if (open(cx, up - 1)) return *edge = y0_ + up * kCell, kSouth;
  return kNoDoor;
}

bool Terrain::Rung(float wx, float wy) const {
  const int x = (int)std::floor((wx - x0_) / kCell), y = (int)std::floor((wy - y0_) / kCell);
  return !room_ && !ground_.empty() && x >= 0 && y >= 0 && x < w_ && y < h_ && (kind_[I(x, y)] == kStairs || ladder_[I(x, y)] >= 0);
}

// A doorway may be painted on the slope up from the floor. Who goes through it stays as high as the floor before it,
// only stairs lead up or down.
float Terrain::FeetAt(float wx, float wy, float door_y, bool below) const {
  const float here = GroundAt(wx, wy, below);
  float edge;
  if (!indoors()) return here;
  Way way = DoorAt(wx, door_y, &edge);
  int cx = (int)std::floor((wx - x0_) / kCell), cy = (int)std::floor((door_y - 6 - y0_) / kCell);
  // Farther on he is inside of the wall behind the door: then it is the door he came through.
  auto inside = [&](int x, int y) { return x >= 0 && y >= 0 && x < w_ && y < h_ ? (int)room_door_[I(x, y)] : 2; };
  if (way == kNoDoor && inside(cx, cy) == 3) {
    bool found = false;
    for (int d = 1; d < 7 && !found; d++)
      for (int k = 0; k < 4 && !found; k++) {
        const int x = cx + d * ((k == 0) - (k == 1)), y = cy + d * ((k == 2) - (k == 3));
        if (inside(x, y) == 1) cx = x, cy = y, found = true;
      }
    if (!found) return here;
    way = DoorAt(x0_ + (cx + 0.5f) * kCell, y0_ + (cy + 0.5f) * kCell + 6, &edge);
  } else if (way == kNoDoor && inside(cx, cy) != 1) {
    return here;
  }
  for (int dy = -1; dy <= 1; dy++)
    for (int dx = -1; dx <= 1; dx++) {
      const int x = cx + dx, y = cy + dy;
      if (x < 0 || y < 0 || x >= w_ || y >= h_) continue;
      const uint8_t a = attr_[I(x, y)];
      if ((a >= 0x30 && a < 0x40) || a == 0x5e || a == 0x5f) return here;
    }
  auto level = [&](float floor) { return here < floor - 6 ? here : floor; };
  if (way == kWest || way == kEast) return level(GroundAt(edge + (way == kWest ? 4 : -4), wy, below));
  if (way != kNoDoor) return level(GroundAt(wx, edge + (way == kNorth ? 4 : -4), below));
  // Some doors have their floor in a part that does not count as the room: it lies right before them.
  for (int k = -1; k <= 1; k += 2) {
    int y = cy;
    while (inside(cx, y) == 1) y -= k;
    if ((inside(cx, y) == 0 || inside(cx, y) == 2) && (attr_[I(cx, y)] == 0 || attr_[I(cx, y)] == 9)) return level(GroundAt(wx, y0_ + (y + 0.5f) * kCell, below));
  }
  return here;
}

float Terrain::LadderFront(float wx, float wy) const {
  const float before = wy + GroundAt(wx, wy), kAhead = 4;
  if (ground_.empty()) return before;
  if (room_) {  // in a door one stands inside of the wall
    const int cx = (int)((wx - x0_) / kCell), cy = (int)((wy - 6 - y0_) / kCell);
    if (cx >= 0 && cy >= 0 && cx < w_ && cy < h_ && room_door_[I(cx, cy)] == 1) return before + 48;
    // Short steps up to a high floor lean over their own foot. Who climbs them stands in front of them.
    auto step = [&](float y) {
      const int sx = (int)((wx - x0_) / kCell), sy = (int)((y - y0_) / kCell);
      return sx >= 0 && y >= y0_ && sx < w_ && sy < h_ && room_step_[I(sx, sy)];
    };
    float up = wy;
    while (up > wy - 16 && !step(up)) up -= 2;
    float front = before;
    for (; step(up); up -= 2) front = std::max(front, up + GroundAt(wx, up));
    // The projected depth of a steep flight barely changes across its steps.
    // Bring the whole figure in front of the treads without moving its feet on screen.
    const int foot = (int)((wy - y0_) / kCell);
    const bool steep = cx >= 0 && cy >= 0 && cx < w_ && cy < h_ && (kind_[I(cx, cy)] == kStairs || (foot < h_ && kind_[I(cx, foot)] == kStairs));
    const float usual = steep ? before + 24 : before;
    return front > before ? std::max(usual, std::max(front, up + GroundAt(wx, up)) + kAhead) : usual;
  }
  auto rung = [&](float y) {
    const int cx = (int)((wx - x0_) / kCell), cy = (int)((y - y0_) / kCell);
    return cx >= 0 && y >= y0_ && cx < w_ && cy < h_ && (kind_[I(cx, cy)] == kStairs || ladder_[I(cx, cy)] >= 0);
  };
  if (!rung(wy) && !rung(wy - 4)) return before;
  float front = before, low = before, y = wy;
  for (float up = wy - 4; up > wy - 32 && rung(up); up -= 2) front = std::max(front, up + GroundAt(wx, up));
  for (; y < wy + 64 && rung(y); y += 2) low = std::max(low, y + GroundAt(wx, y));
  if (low > y + GroundAt(wx, y) + 0.5f) front = std::max(front, low);  // else plain stairs, which come closer all the way
  return front + kAhead;
}

bool Terrain::WaterAt(float wx, float wy) const {
  const int x = (int)std::floor((wx - x0_) / kCell), y = (int)std::floor((wy - y0_) / kCell);
  if (room_ || ground_.empty() || x < 0 || y < 0 || x >= w_ || y >= h_) return false;
  if (frozen_ && (size_t)I(x, y) < icy_.size() && icy_[I(x, y)]) return false;
  return deck_[I(x, y)] < 0 && stage_[I(x, y)] < 0 && (kind_[I(x, y)] == kWater || afloat_[I(x, y)]);
}

bool Terrain::SandAt(float wx, float wy) const {
  const int x = (int)std::floor((wx - x0_) / kCell), y = (int)std::floor((wy - y0_) / kCell);
  if (room_ || seen_words_.empty() || x < 0 || y < 0 || x >= w_ || y >= h_ || raised_[I(x, y)]) return false;
  switch (seen_words_[I(x, y)] & 0x3ff) {
  case 0x10e: case 0x10f: case 0x11e: case 0x11f: case 0x0aa: case 0x0ba: case 0x079: case 0x08c: case 0x08e: case 0x0af: return true;
  }
  return false;
}

bool Terrain::HighGrassAt(float wx, float wy) const {
  const int x = (int)std::floor((wx - x0_) / kCell), y = (int)std::floor((wy - y0_) / kCell);
  return !room_ && !grass_.empty() && x >= 0 && y >= 0 && x < w_ && y < h_ && grass_[I(x, y)];
}

bool Terrain::GrassAt(const Hd2dScene &s, float wx, float wy, bool earth) const {
  const int x = (int)std::floor((wx - x0_) / kCell), y = (int)std::floor((wy - y0_) / kCell);
  if (room_ || seen_words_.empty() || s.w != w_ || s.h != h_ || s.x0 != x0_ || s.y0 != y0_ || x < 0 || y < 0 || x >= w_ || y >= h_) return false;
  const int i = I(x, y);
  if (s.mood == kHd2dMood_Peak || s.mood == kHd2dMood_DarkPeak || raised_[i] || grass_[i] || (attr_[i] != 0x00 && attr_[i] != 0x48) || LowerAt(wx, wy) != kNothing || Rung(wx, wy)) return false;
  const uint16_t word = s.words[i], *tile = s.vram + s.bg_tile_addr + (word & 0x3ff) * 16;
  int count = 0;
  for (int k = 0; k < 64; k++) {
    const uint16_t a = tile[k >> 3], b = tile[(k >> 3) + 8];
    const int c = (a >> (k & 7) & 1) | (a >> ((k & 7) + 8) & 1) << 1 | (b >> (k & 7) & 1) << 2 | (b >> ((k & 7) + 8) & 1) << 3;
    const int rgb = s.full_colours[c ? (word >> 10 & 7) * 16 + c : 0];
    const int red = rgb & 31, green = rgb >> 5 & 31, blue = rgb >> 10 & 31;
    if (earth) { count += s.dark_world ? abs(red - 16) < 2 && abs(green - 12) < 2 && abs(blue - 7) < 2 : red > 15 && red < 20 && green > 13 && green < 19 && green < red && blue > 6 && blue < 11; continue; }
// The lawn, not the pale paving. In the dark world it is olive, and the bare earth redder.
    count += s.dark_world ? red < green + 3 && green < red + 4 && green < 20 && green > 9 && blue * 5 < green * 3 + 3 : green > blue + 3 && green > red + 2 && red * 3 < green * 2 && blue * 3 < green * 2;
  }
  return count >= 46;
}

int Terrain::DepthAt(float wx, float wy) const {
  const int x = (int)std::floor((wx - x0_) / kCell), y = (int)std::floor((wy - y0_) / kCell);
  return room_ || depth_.empty() || x < 0 || y < 0 || x >= w_ || y >= h_ ? 0 : depth_[I(x, y)];
}

float Terrain::DepthEdge(float wx, float wy) const {
  const int x = (int)std::floor((wx - x0_) / kCell), y = (int)std::floor((wy - y0_) / kCell);
  return room_ || depth_edge_.empty() || x < 0 || y < 0 || x >= w_ || y >= h_ ? 0 : depth_edge_[I(x, y)];
}

bool Terrain::UnderBridge(float wx, float wy) const {
  const int x = (int)std::floor((wx - x0_) / kCell), y = (int)std::floor((wy - y0_) / kCell);
  return room_ && x >= 0 && y >= 0 && x < w_ && y < h_ && room_under_[I(x, y)] != kNoFloor;
}

float Terrain::GroundAt(float wx, float wy, bool below) const {
  if (ground_.empty()) return 0;
  float fx = std::min(std::max((wx - x0_) / kCell, 0.0f), w_ - 0.001f);
  float fy = std::min(std::max((wy - y0_) / kCell, 0.0f), h_ - 0.001f);
  int x = (int)fx, y = (int)fy;
  if (const float h = room_ && below ? LowerAt(wx, wy) : kNothing; h != kNothing) return h;
  if (room_) return RoomGround(fx, fy);
  if (deck_[I(x, y)] >= 0) return DeckHeight(decks_[deck_[I(x, y)]], fx, fy);
  if (stage_[I(x, y)] >= 0) return stages_[stage_[I(x, y)]].high;
  fx -= x, fy -= y;
  const bool sea = kind_[I(x, y)] == kWater || afloat_[I(x, y)];
  auto high = [&](int v) { return sea ? std::min(ground_[v], sea_[v]) : ground_[v]; };
  const float a = high(V(x, y)) * (1 - fx) + high(V(x + 1, y)) * fx, b = high(V(x, y + 1)) * (1 - fx) + high(V(x + 1, y + 1)) * fx;
  const int bank = bank_[I(x, y)];
  return a * (1 - fy) + b * fy - (bank < 0 ? 0 : banks_[bank][(int)(fy * 8 + 0.5f) * 9 + (int)(fx * 8 + 0.5f)]);
}

bool Terrain::TopAt(float wx, float wy, float *high) const {
  const float fx = (wx - x0_) / kCell, fy = (wy - y0_) / kCell;
  if (room_ || raised_.empty() || fx < 0 || fy < 0 || fx >= w_ || fy >= h_) return false;
  const int x = (int)fx, y = (int)fy, i = I(x, y);
  if (!raised_[i]) return false;
  const Corners &c = corner_[i];
  const float u = fx - x, v = fy - y;
  *high = (c.nw * (1 - u) + c.ne * u) * (1 - v) + (c.sw * (1 - u) + c.se * u) * v;
  return true;
}

void Terrain::Dump(const char *path) const {
  FILE *f = fopen(path, "wb");
  if (!f) return;
  int head[4] = { w_, h_, x0_, y0_ };
  fwrite(head, sizeof(head), 1, f);
  fwrite(ground_.data(), sizeof(float), ground_.size(), f);
  fwrite(kind_.data(), 1, kind_.size(), f);
  fwrite(attr_.data(), 1, attr_.size(), f);
  fwrite(plains_.data(), sizeof(int), plains_.size(), f);
  for (int k = 0; k < w_ * h_; k++) fputc(raised_[k] ? stone_[k] ? stone_[k] : 1 : 0, f);
  fclose(f);
}

}  // namespace hd2d
