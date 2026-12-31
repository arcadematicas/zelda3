// Houses, caves and dungeons. The game draws a room as an open box seen from above: a floor and around
// it a ring of walls that lean outwards, all in the same way. So the shape follows from the collision
// types alone: the wall in the north stands upright, those at the sides lean a little so that one can see
// them, the one in the south leans the same way and is seen from behind.
// A floor pixel (x, y) at height h lies at (x, h, y + h), like outside.
#include "hd2d/terrain.h"
#include "hd2d/settings.h"

#include <algorithm>
#include <map>
#include <set>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <unordered_map>

namespace hd2d {

namespace {
const float kCell = 8;
const float kLeanOut = 0.4f;    // of the walls at the sides
const float kBorder = 9;        // height of the southern border
const uint16_t kSkyWord = 0x18c9;

constexpr float kStairsOwn = 1e-4f;  // marks the steps of a flight, too little to change its height
bool WallType(uint8_t a) { return a == 0x01 || a == 0x04 || (a >= 0x18 && a <= 0x1b); }
bool Ledge(uint8_t a) { return a >= 0x28 && a <= 0x2f; }
bool Track(uint8_t a) { return a >= 0xb0 && a <= 0xbe; }  // the rails a platform rides on, over the abyss
bool Passage(uint8_t a) { return (a >= 0x80 && a <= 0xbf) || a >= 0xf0 || (a >= 0x30 && a <= 0x39) || a == 0x5e || a == 0x5f; }
bool Slope(uint8_t a) { return a >= 0x10 && a <= 0x13; }
bool Steps(uint8_t a) { return a == 0x1d || a == 0x1e || a == 0x1f || a == 0x22 || (a >= 0x3d && a <= 0x3f); }
bool Thing(uint8_t a) {
  return a == 0x02 || a == 0x03 || a == 0x26 || a == 0x27 || a == 0x43 || a == 0x44 || (a >= 0x58 && a <= 0x5d) || a == 0x63 ||
         (a >= 0x6c && a <= 0x7f) || (a >= 0xc0 && a <= 0xef);
}
}  // namespace

// The statues of the palaces, 4 x 4 cells. 1: a figure, 2: one with a tablet in front of it, 3: a bowl with the face of a skull
template <class Word> int Figure(const Word &word, int x, int y) {
  auto row = [&](int k, int a, int b) { return word(x, y + k) == a && word(x + 1, y + k) == b && word(x + 2, y + k) == (b | 0x4000) && word(x + 3, y + k) == (a | 0x4000); };
  if (row(0, 0x104, 0x105) && row(1, 0x114, 0x115) && row(2, 0x124, 0x125) && row(3, 0x134, 0x135)) return 3;
  if (!row(0, 0x14a, 0x14b) || !row(1, 0x15a, 0x15b)) return 0;
  return row(2, 0x16a, 0x16b) && row(3, 0x17a, 0x17b) ? 1 : row(2, 0x16a, 0x129) && row(3, 0x17a, 0x139) ? 2 : 0;
}

// What each cell of a room is. Works on the 64 x 64 cells of the room.
void RoomPlan::Make(const uint16_t *words, const uint8_t *attr, const uint8_t *low, int stride) {
  // A dam across a channel: seen from the front it is ten cells wide at the top and four at the bottom, three
  // cells high, with a rim on top. Behind and below it the channel goes on like in the two rows above.
  dams.clear();
  for (int y = 2; y + 4 <= kN; y++)
    for (int x = 0; x + 10 <= kN; x++) {
      auto is = [&](int dx, int dy, uint8_t a) { return attr[(y + dy) * stride + x + dx] == a; };
      bool rim = is(1, 1, 0x18) && is(8, 1, 0x19) && is(2, 2, 0x18) && is(7, 2, 0x19);
      for (int k = 0; k < 10 && rim; k++) rim = is(k, 0, 2) && (k < 2 || k > 7 || is(k, 1, 2));
      if (rim) dams.push_back({ x, y });
    }
  auto beside_dam = [&](int x, int y) {
    for (const auto &d : dams)
      if (x >= d.first && x < d.first + 10 && y >= d.second && y < d.second + 4) return d.second - 2 + ((y - d.second) & 1);
    return y;
  };
  auto at = [&](int x, int y) { return attr[beside_dam(x, y) * stride + x]; };
  auto word = [&](int x, int y) { return words[beside_dam(x, y) * stride + x]; };
  auto in = [](int x, int y) { return x >= 0 && y >= 0 && x < kN && y < kN; };
  // Beyond the walls lies a pattern of 4 x 2 cells. Mostly it starts in the upper left corner, but a
  // hall that goes on in the next room can lie there. It is the most frequent one at the border.
  int most = -1;
  out_x = out_y = 0;
  for (int by = 0; by < kN; by += 2)
    for (int bx = 0; bx < kN; bx += 4) {
      if (bx && by && bx < kN - 4 && by < kN - 2) continue;
      int same = 0;
      bool solid = true;
      for (int k = 0; k < 8; k++) solid &= at(bx + (k & 3), by + (k >> 2)) == 1;
      if (!solid) continue;
      for (int i = 0; i < kN * kN; i++) same += at(i % kN, i / kN) == 1 && word(i % kN, i / kN) == word(bx + (i & 3), by + (i / kN & 1));
      if (same > most) most = same, out_x = bx, out_y = by;
    }
  for (int i = 0; i < kN * kN; i++) {
    const int x = i % kN, y = i / kN;
    const uint8_t a = at(x, y);
    kind[i] = a == kHd2dAttr_Rock ? kOut : a == 1 && word(x, y) == word(out_x + (x & 3), out_y + (y & 1)) ? kOut : WallType(a) || Ledge(a) ? kWall : Track(a) ? kFloor : Passage(a) ? kDoor : Thing(a) ? kThing : Steps(a) ? kSteps : Slope(a) ? kSlope : kFloor;
  }
  // The two balconies of Agahnim: around them is the open sky, which counts as floor.
  int sky_cells = 0;
  for (int i = 0; i < kN * kN; i++) sky_cells += at(i % kN, i / kN) == 0 && word(i % kN, i / kN) == kSkyWord;
  open_sky = sky_cells > 500;
  for (int i = 0; i < kN * kN && open_sky; i++)
    if (at(i % kN, i / kN) == 0 && word(i % kN, i / kN) == kSkyWord) kind[i] = kOut, out_x = i % kN & ~3, out_y = i / kN & ~1;
    else if (const int t = word(i % kN, i / kN) & 0x3ff; t == 0x199 || t == 0x1a4 || t == 0x1a7 || t == 0x1a8) kind[i] = kWall;  // the rails and what is between them
  // A hatch in the wall is part of it.
  for (int y = 0; y < kN; y++)
    for (int x = 2; x < kN - 2; x++)
      if (at(x, y) == 0x54 && (kind[y * kN + x - 1] == kWall || kind[y * kN + x - 2] == kWall) && (kind[y * kN + x + 1] == kWall || kind[y * kN + x + 2] == kWall)) kind[y * kN + x] = kWall;
  // Around a door in a side wall that is still shut a little floor is marked, and its frame counts as a thing. It is all part of the wall.
  for (int y = 1; y + 2 < kN; y++)
    for (int x = 1; x + 2 < kN; x++) {
      if (at(x, y) < 0xf0 || at(x + 1, y) < 0xf0 || at(x, y + 1) < 0xf0 || at(x + 1, y + 1) < 0xf0) continue;
      for (int side = 0; side < 2; side++)
        for (int k = -1; k < 3; k += 3) {
          const int frame = (y + k) * kN + x + side, floor = (y + k) * kN + x + 1 - side;
          if (at(frame % kN, y + k) == 2 && at(floor % kN, y + k) == 0 && kind[floor + (side ? -1 : 1)] <= kOut && kind[floor + (side ? -1 : 1)] != kFloor) kind[frame] = kind[floor] = kDoor;
        }
    }
  // Stairs down into a channel without water count as shallow water (8) between their two rails.
  for (int i = 0; i < kN * kN; i++) {
    const int x = i % kN, y = i / kN;
    auto held = [&](int cx, int cy) { return in(cx, cy) && (kind[cy * kN + cx] == kThing || kind[cy * kN + cx] == kWall); };
    if (at(x, y) != 8 || !held(x - 1, y)) continue;
    int wide = 1, y0 = y, y1 = y;
    while (wide < 6 && in(x + wide, y) && at(x + wide, y) == 8) wide++;
    if (wide > 4 || !held(x + wide, y)) continue;
    while (y1 - y < 5 && in(x, y1 + 1) && at(x, y1 + 1) == 8 && held(x - 1, y1 + 1) && held(x + wide, y1 + 1)) y1++;
    // One of its rows can be marked over the rails too.
    auto flared = [&](int cy) { return in(x, cy) && at(x - 1, cy) == 8 && at(x + wide - 1, cy) == 8 && at(x + wide, cy) == 8 && held(x - 2, cy) && held(x + wide + 1, cy); };
    auto rail_row = [&](int cy) { kind[cy * kN + x - 1] = kind[cy * kN + x + wide] = kThing; };
    if (x > 1 && flared(y1 + 1)) rail_row(++y1);
    if (x > 1 && flared(y0 - 1)) rail_row(--y0);
    auto rails = [&](int cy) { return in(x, cy) && at(x, cy) == 0 && (at(x - 1, cy) == 2 || at(x - 1, cy) == 3) && (at(x + wide, cy) == 2 || at(x + wide, cy) == 3); };
    if (rails(y0 - 1)) y0--;
    if (rails(y1 + 1)) y1++;
    if (y1 - y0 < 1 || !in(x, y0 - 1) || !in(x, y1 + 1) || at(x, y0 - 1) != 0 || at(x, y1 + 1) != 0) continue;
    for (int cy = y0; cy <= y1; cy++)
      for (int k = 0; k < wide; k++) kind[cy * kN + x + k] = kSteps;
  }
  // Stairs in a slope: only their middle counts as steps. They are as long as the slope beside them, and their rails
  // lie in it. An end of a rail that is drawn on the floor before or behind it is no box either.
  for (int i = 0; i < kN * kN; i++) {
    const int x = i % kN, y = i / kN;
    auto step = [&](int cx, int cy) { return in(cx, cy) && Steps(at(cx, cy)) && kind[cy * kN + cx] == kSteps; };
    auto beam = [&](int cx, int cy) { return in(cx, cy) && kind[cy * kN + cx] == kWall && at(cx, cy) == 1; };
    if (!step(x, y) || step(x, y - 1)) continue;
    int wide = 1, y1 = y;
    while (wide < 9 && step(x + wide, y)) wide++;
    while (step(x, y1 + 1)) y1++;
    // In the tomb a part of the rails counts as furniture although it lies in the slope as well.
    auto post = [&](int cx, int cy, int side) { return in(cx + side, cy) && kind[cy * kN + cx] == kThing && at(cx, cy) == 2 && kind[cy * kN + cx + side] == kWall && at(cx + side, cy) == 4; };
    int beams = 0, posts = 0;
    for (int cy = y; cy <= y1; cy++) beams += beam(x - 1, cy) && beam(x + wide, cy), posts += post(x - 1, cy, -1) && post(x + wide, cy, 1);
    if (beams && posts && beams + posts == y1 + 1 - y) {
      if (getenv("STAIRS")) fprintf(stderr, "POSTS %d,%d wide %d\n", x, y, wide);
      for (int cy = y; cy <= y1; cy++) kind[cy * kN + x - 1] = kind[cy * kN + x + wide] = kWall;
    } else if (!beam(x - 1, y)) {
      continue;
    } else if (!beam(x + wide, y) || !beam(x - 1, y1) || !beam(x + wide, y1)) continue;
    for (int way = -1; way <= 1; way += 2) {
      const int cy = way < 0 ? y - 1 : y1 + 1;
      if (!in(x - 2, cy) || !in(x + wide + 1, cy)) continue;
      uint8_t *row = &kind[cy * kN];
      if (row[x - 1] != kThing || row[x + wide] != kThing || at(x - 1, cy) != 2 || at(x + wide, cy) != 2) continue;
      if (getenv("STAIRS")) fprintf(stderr, "STAIRS %d,%d wide %d rows %d end %d slope %d\n", x, y, wide, y1 + 1 - y, way, row[x - 2] == kWall && row[x + wide + 1] == kWall);
      // Where a railing runs beside them the drawing tells which end is the upper one.
      const uint8_t left = row[x - 2], right = row[x + wide + 1];
      const bool upper = (word(x - 1, cy) & 0x3ff) == 0x4d;
      if ((left == kWall || left == kThing) && (right == kWall || right == kThing) && (left == kWall || right == kWall || upper)) {
        row[x - 1] = row[x + wide] = kWall;
        for (int side = 0; side < 2; side++)  // no slope there: the rail goes up with the steps
          for (int k = std::min(y, cy); (side ? right : left) == kThing && k <= std::max(y1, cy); k++) kind[k * kN + (side ? x + wide : x - 1)] = kSteps;
        for (int k = 0; k < wide; k++) row[x + k] = kSteps;
      } else {
        row[x - 1] = row[x + wide] = kFloor;
      }
    }
  }
  blank.assign(kN * kN, 0);
  for (int i = 0; i < kN * kN; i++) blank[i] = (Passage(at(i % kN, i / kN)) || Steps(at(i % kN, i / kN))) && word(i % kN, i / kN) == word(out_x + (i % kN & 3), out_y + (i / kN & 1));
  for (int i = kN; i < kN * kN; i++)
    if (blank[i] && Steps(at(i % kN, i / kN)))
      for (int k = i - kN - (i % kN > 0); k <= i - kN + (i % kN < kN - 1); k++) blank[k] |= word(k % kN, k / kN) == word(out_x + (k % kN & 3), out_y + (k / kN & 1)) && at(k % kN, k / kN) != 1;
  std::vector<int> inner;
  // The inner part of a statue can count as wall.
  for (int i = 0; i < kN * kN; i++) {
    const int x = i % kN, y = i / kN;
    if (kind[i] != kWall || Ledge(at(x, y)) || x == 0 || kind[i - 1] != kThing) continue;
    int wide = 1, rows = 1;
    while (wide < 5 && in(x + wide, y) && kind[i + wide] == kWall) wide++;
    while (rows < 5 && in(x, y + rows) && kind[i + rows * kN] == kWall) rows++;
    int left = 1, right = wide;
    while (in(x - left, y) && kind[i - left] == kThing) left++;
    while (in(x + right, y) && kind[i + right] == kThing) right++;
    if ((!in(x - left, y) || kind[i - left] != kFloor) && (!in(x + right, y) || kind[i + right] != kFloor)) continue;
    if (wide < 5 && rows < 5 && in(x + wide, y + rows) && kind[i + wide] == kThing && kind[i + rows * kN] == kThing) {
      // A statue is plain stone inside. A block with anything else in it is a piece of wall beside pots or pillars.
      bool stone = true;
      for (int k = 0; k < wide * rows; k++) stone &= at(x + k % wide, y + k / wide) == 0x01;
      if (stone)
      for (int k = 0; k < wide * rows; k++) inner.push_back(i + k % wide + k / wide * kN);
    }
  }
  for (int i : inner) kind[i] = kThing;
  // Windows, shelves and the like in a wall.
  hung.assign(kN * kN, 0);
  auto wallish = [&](int x, int y) { return in(x, y) && (kind[y * kN + x] == kWall || kind[y * kN + x] == kDoor || kind[y * kN + x] == kOut); };
  for (int turn = 0; turn < 2; turn++) {
    std::vector<int> found, steps;
    for (int i = 0; i < kN * kN; i++) {
      if (kind[i] != kThing || (at(i % kN, i / kN) != 2 && (at(i % kN, i / kN) & 0xfc) != 0x6c)) continue;  // 6c to 6f: a curtain
      for (int k = 0; k < 2; k++) {
        const int dx = k == 0, dy = k == 1, x = i % kN, y = i / kN;
        int a = 1, b = 1;
        while (a < 26 && in(x - dx * a, y - dy * a) && kind[(y - dy * a) * kN + x - dx * a] == kThing) a++;
        while (b < 26 && in(x + dx * b, y + dy * b) && kind[(y + dy * b) * kN + x + dx * b] == kThing) b++;
        // Furniture between two walls has floor on its other two sides.
        int c = 1, d = 1;
        while (in(x - dy * c, y - dx * c) && kind[(y - dx * c) * kN + x - dy * c] == kThing) c++;
        while (in(x + dy * d, y + dx * d) && kind[(y + dx * d) * kN + x + dy * d] == kThing) d++;
        const bool rail = in(x - dx * a, y - dy * a) && in(x + dx * b, y + dy * b) && Ledge(at(x - dx * a, y - dy * a)) && Ledge(at(x + dx * b, y + dy * b));
        // A rail from the wall to where one can jump down.
        int thin = 0, brink = 0;
        for (int t = 1 - a; t < b; t++) {
          const int cx = x + dx * t, cy = y + dy * t;
          thin += !(in(cx - dy, cy - dx) && kind[(cy - dx) * kN + cx - dy] == kThing) && !(in(cx + dy, cy + dx) && kind[(cy + dx) * kN + cx + dy] == kThing);
          if (!in(cx - dy, cy - dx) || !in(cx + dy, cy + dx)) continue;
          const bool e0 = Ledge(at(cx - dy, cy - dx)), e1 = Ledge(at(cx + dy, cy + dx));
          brink += (e0 && kind[(cy + dx) * kN + cx + dy] == kFloor) || (e1 && kind[(cy - dx) * kN + cx - dy] == kFloor);
        }
        if (thin * 2 >= a + b - 1 && brink * 2 >= a + b - 1 && !rail) continue;
        if (thin * 2 >= a + b - 1 && in(x - dx * a, y - dy * a) && in(x + dx * b, y + dy * b) && Ledge(at(x - dx * a, y - dy * a)) != Ledge(at(x + dx * b, y + dy * b))) continue;
        // Or it stands at the foot of a wall (4). A window has the wall above it.
        auto above = [&](int cx, int cy) { return wallish(cx, cy) && at(cx, cy) != 4 && (low[i] || !low[cy * kN + cx]); };  // not the wall of the lower floor below a rail
        if (!rail && !above(x - dy * c, y - dx * c) && !above(x + dy * d, y + dx * d)) continue;
        const bool rim = (in(x - dy * c, y - dx * c) && Ledge(at(x - dy * c, y - dx * c))) || (in(x + dy * d, y + dx * d) && Ledge(at(x + dy * d, y + dx * d)));
        // Or it fills the gap between a diagonal wall and the next one, like the foot of a pillar beside a door.
        const bool w0 = wallish(x - dx * a, y - dy * a), w1 = wallish(x + dx * b, y + dy * b);
        auto bend = [&](int cx) { return dx && c == 1 && d == 1 && a + b < 8 && in(cx, y) && kind[y * kN + cx] == kSlope && in(cx, y - 1) && above(cx, y - 1) && above(x, y - 1); };
        // Or a long hanging like a banner that reaches from the wall to the stairs before a doorway.
        auto way_in = [&](int cx) { return dx && c == 1 && a + b >= 6 && in(cx, y) && in(cx, y - 1) && kind[y * kN + cx] == kFloor && kind[(y - 1) * kN + cx] == kDoor && above(x, y - 1); };
        if (a + b >= (rim ? 14 : 26)) continue;
        if ((w0 && w1) || (w0 && bend(x + b)) || (w1 && bend(x - a))) found.push_back(i);
        else if ((w0 && way_in(x + b)) || (w1 && way_in(x - a))) {
          found.push_back(i), hung[i] = 1;
          // The stairs before the doorway are a part of it.
          for (int cx = way_in(x + b) ? x + b : x - a; way_in(cx) && std::abs(cx - x) < 26; cx += way_in(x + b) ? 1 : -1) steps.push_back(y * kN + cx);
        }
      }
    }
    for (int i : found) kind[i] = kWall;
    for (int i : steps) kind[i] = kDoor;
  }
  std::vector<uint8_t> rail_side(kN * kN, 0);
  // The strip of floor right beside a rail can count as furniture, so that nothing gets too close to it.
  for (int k = 0; k < 2; k++) {
    const int along = k ? 1 : kN, across = k ? kN : 1;
    auto strip = [&](int x, int y) { return in(x, y) && kind[y * kN + x] == kThing && at(x, y) == 2; };
    for (int i = 0; i < kN * kN; i++) {
      const int x = i % kN, y = i / kN, dx = k, dy = 1 - k;
      if (!strip(x, y) || strip(x - dx, y - dy)) continue;
      int n = 0;
      while (strip(x + dx * n, y + dy * n)) n++;
      for (int side = -1; side <= 1; side += 2) {
        int rail = 0, floor = 0;
        for (int d = 0; d < n; d++) {
          const int cx = x + dx * d, cy = y + dy * d;
          rail += in(cx + dy * side, cy + dx * side) && Ledge(at(cx + dy * side, cy + dx * side)) && (low[i] || !low[(cy + dx * side) * kN + cx + dy * side]);
          floor += in(cx - dy * side, cy - dx * side) && kind[i + along * d - across * side] == kFloor;
        }
        if (rail < 4 || rail * 2 < n || floor < rail) continue;
        auto pit = [&](int cx, int cy) { return in(cx, cy) && at(cx, cy) == 0x20; };
        if (pit(x - dx, y - dy) || pit(x + dx * n, y + dy * n)) continue;
        for (int d = 0; d < n; d++) kind[i + along * d] = kFloor, rail_side[i + along * d] = 1;
        break;
      }
    }
  }
  // Small pieces of wall or of floor inside of or beside a thing belong to it. In the second turn also
  // those that touch the foot of a wall (4), like barrels in a corner.
  for (int turn = 0; turn < 2; turn++) {
    std::vector<uint8_t> seen(kN * kN, 0);
    for (int i = 0; i < kN * kN; i++) {
      if (turn && (kind[i] != kWall || at(i % kN, i / kN) != 1)) continue;
      if (seen[i] || (kind[i] != kWall && kind[i] != kFloor)) continue;
      std::vector<int> piece(1, i);
      seen[i] = 1;
      bool thing = false, other = false;
      for (size_t q = 0; q < piece.size(); q++)
        for (int k = 0; k < 4; k++) {
          const int nx = piece[q] % kN + (k == 0) - (k == 1), ny = piece[q] / kN + (k == 2) - (k == 3), j = ny * kN + nx;
          if (!in(nx, ny)) { other = true; continue; }
          if (turn && kind[j] == kWall && at(nx, ny) == 4) continue;
          if (turn && kind[j] == kWall && at(nx, ny) != 1) { other = true; continue; }
          if (kind[j] == kind[i] && !seen[j]) seen[j] = 1, piece.push_back(j);
          else if (kind[j] == kThing) thing = true;
          else if (kind[j] != kind[i] && !(kind[i] == kWall && kind[j] == kFloor)) other = true;
        }
      bool brink = kind[i] == kWall;  // the edge between two posts, where nothing stands
      for (int c : piece) {
        const int x = c % kN, y = c / kN;
        auto deep = [&](int cx, int cy) { return in(cx, cy) && low[cy * kN + cx]; };
        auto ground = [&](int cx, int cy) { return in(cx, cy) && kind[cy * kN + cx] == kFloor && !low[cy * kN + cx]; };
        brink &= Ledge(at(x, y)) && ((deep(x - 1, y) && ground(x + 1, y)) || (deep(x + 1, y) && ground(x - 1, y)) || (deep(x, y - 1) && ground(x, y + 1)) || (deep(x, y + 1) && ground(x, y - 1)));
      }
      // The slopes below an opening in the floor, seen through it, are no part of the rail around it.
      bool hole = kind[i] == kWall;
      for (int c : piece) hole &= low[c] != 0;
      if (piece.size() <= 9 && thing && !other && !hole)
        for (int c : piece) kind[c] = brink ? kFloor : kThing;
    }
  }
  // Behind the altar of the chapel: the carving above the opening is a part of the wall, whatever the game says about it.
  for (int y = 1; y + 1 < kN; y++)
    for (int x = 0; x + 3 < kN; x++) {
      const int i = y * kN + x;
      if (kind[i] != kFloor || kind[i + 3] != kFloor || kind[i + 1] != kDoor || kind[i + 2] != kDoor || kind[i - kN] != kWall || kind[i + kN] != kWall || kind[i + 3 - kN] != kWall || kind[i + 3 + kN] != kWall) continue;
      if (getenv("STAIRS")) fprintf(stderr, "CARVING %d,%d\n", x, y);
      for (int k = 0; k < 12; k++) kind[(y - 1 + k / 4) * kN + x + k % 4] = kWall;
    }
  // Floors that belong together. Doors are left out, so that every room is one for itself.
  area.assign(kN * kN, -1);
  areas = 0;
  auto open = [&](int i) { return kind[i] == kFloor || kind[i] == kSlope; };
  std::vector<int> queue;
  // A railed pit with a ledge in the walls around it is a shaft of its own, also where a gap in the rail lets one fall in
  // from the floor beside it. Counted with that floor, it would be as high up as that.
  auto pit = [&](int i) { return open(i) && at(i % kN, i / kN) == 0x20; };
  std::vector<uint8_t> shaft(kN * kN, 0), seen(kN * kN, 0);
  for (int i = 0; i < kN * kN; i++) {
    if (!pit(i) || seen[i]) continue;
    queue.assign(1, i), seen[i] = 1;
    bool walled = false, door = false;  // a door in the wall would be torn where the wall goes down below it
    int open_edge = 0, rail_edge = 0;  // where it borders on floor, and on a rail or the like
    for (size_t q = 0; q < queue.size(); q++)
      for (int k = 0; k < 4; k++) {
        const int dx = (k == 0) - (k == 1), dy = (k == 2) - (k == 3), x = queue[q] % kN, y = queue[q] / kN;
        const int nx = x + dx, ny = y + dy;
        if (!in(nx, ny)) continue;
        if (pit(ny * kN + nx)) {
          if (!seen[ny * kN + nx]) seen[ny * kN + nx] = 1, queue.push_back(ny * kN + nx);
          continue;
        }
        open_edge += open(ny * kN + nx), rail_edge += kind[ny * kN + nx] == kThing;
        for (int n = 1; n <= 3 && in(x + n * dx, y + n * dy) && kind[(y + n * dy) * kN + x + n * dx] == kWall; n++) walled |= Ledge(at(x + n * dx, y + n * dy));
        if (in(nx, ny) && kind[ny * kN + nx] == kWall)
          for (int way = -1; way <= 1; way += 2)  // along this wall, a little beyond the pit's end too
            for (int n = 1; n <= 4; n++) {
              const int cx = nx + way * n * (dy != 0), cy = ny + way * n * (dx != 0);
              if (!in(cx, cy) || (kind[cy * kN + cx] != kWall && kind[cy * kN + cx] != kDoor)) break;
              door |= kind[cy * kN + cx] == kDoor;
            }
      }
    if (walled && !door && open_edge <= 8 && open_edge < rail_edge)  // a gap in the rail, not an open edge
      for (int c : queue) shaft[c] = 1;
  }
  // Single steps within a room: walking north they go up (1d) or down (3d). Each is a pair of the cells above and
  // below them, the higher one first.
  std::vector<std::pair<int, int>> flights;
  for (int i = kN; i < kN * kN; i++) {
    if (kind[i] != kSteps || kind[i - kN] == kSteps) continue;
    int end = i, way = 0;
    for (; end < kN * kN && kind[end] == kSteps; end += kN) {
      const int a = at(end % kN, end / kN);
      if (a == 0x1d || a == 0x3d) way = a;
    }
    if (way && end < kN * kN && open(i - kN) && open(end)) flights.push_back(way == 0x1d ? std::make_pair(i - kN, end) : std::make_pair(end, i - kN));
  }
  // Where both ends of such steps are one floor, only because the pits around count as floor, the pits are taken out.
  bool apart = false;
  auto flood = [&] {
    area.assign(kN * kN, -1);
    areas = 0;
    for (int i = 0; i < kN * kN; i++) {
      if (!open(i) || area[i] >= 0) continue;
      queue.assign(1, i), area[i] = areas;
      for (size_t q = 0; q < queue.size(); q++) {
        const int x = queue[q] % kN, y = queue[q] / kN;
        for (int k = 0; k < 4; k++) {
          const int nx = x + (k == 0) - (k == 1), ny = y + (k == 2) - (k == 3);
          if (in(nx, ny) && open(ny * kN + nx) && low[ny * kN + nx] == low[i] && shaft[ny * kN + nx] == shaft[i] && (!apart || pit(ny * kN + nx) == pit(i)) && area[ny * kN + nx] < 0) area[ny * kN + nx] = areas, queue.push_back(ny * kN + nx);
        }
      }
      areas++;
    }
  };
  flood();
  for (const auto &f : flights) apart |= area[f.first] == area[f.second];
  if (apart) flood();
  // A floor behind a ledge of n cells lies n cells lower.
  std::vector<std::vector<int>> votes(areas, std::vector<int>(8, 0));
  std::vector<std::vector<int>> firm(votes);  // the same without the edges of an abyss
  std::vector<uint8_t> upper(areas, 0);
  std::vector<int> falls(areas, 0), rises(areas, 0), falls_by(areas, 0);  // ledges that lead down from it, down to it
  std::vector<std::pair<int, int>> moved, stairs, beside;
  struct Fall { int high, low, wide; bool pit; };
  std::vector<Fall> jumps;
  group.resize(areas);
  for (int i = 0; i < areas; i++) group[i] = i;
  std::function<int(int)> root = [&](int i) { return group[i] == i ? i : group[i] = root(group[i]); };
  auto join = [&](int a, int b) { if (a >= 0 && b >= 0) group[root(a)] = root(b); };
  for (int i = 0; i < kN * kN; i++) {
    if (area[i] < 0) continue;
    for (int k = 0; k < 4; k++) {
      const int dx = (k == 0) - (k == 1), dy = (k == 2) - (k == 3);
      int x = i % kN + dx, y = i / kN + dy, n = 1, edge = 0, way = 0;
      if (!wallish(x, y)) {
        // Things and steps stand on the floor beside them and join what is on their other side.
        while (n < 12 && in(x, y) && (kind[y * kN + x] == kThing || kind[y * kN + x] == kSteps)) x += dx, y += dy, n++;
        if (n > 1 && in(x, y) && area[y * kN + x] >= 0) {
          join(area[i], area[y * kN + x]);
          if (kind[(y - dy) * kN + x - dx] == kThing && kind[(i / kN + dy) * kN + i % kN + dx] == kThing) beside.push_back({ area[i], area[y * kN + x] });
          if (kind[(y - dy) * kN + x - dx] == kSteps) stairs.push_back({ area[i], area[y * kN + x] }), stairs.push_back({ area[y * kN + x], area[i] });
        }
        continue;
      }
      bool plain = true;
      for (; n < 12 && wallish(x, y); x += dx, y += dy, n++) {
        if (Ledge(at(x, y))) edge = n;
        plain &= kind[y * kN + x] == kWall;
      }
      // Walls between rooms are thicker. This is a counter, a row of barrels or the like.
      if (plain && !edge && n <= 5 && in(x, y) && area[y * kN + x] >= 0) join(area[i], area[y * kN + x]);
      way = !edge || n < 4 ? 0 : edge == 1 ? 1 : edge == n - 1 ? -1 : 0;  // the ledge lies at the higher floor
      if (edge >= 2 && edge < 8 && way <= 0) votes[area[i]][edge]++, firm[area[i]][edge] += at(i % kN, i / kN) != 0x20;
      else if (edge == 0) {
        bool within = false;  // a door in the slope leads to the ground below
        for (int t = 1; t < 4 && !plain; t++)
          for (int e = -4; e <= 4; e++) {
            const int cx = i % kN + dx * t + dy * e, cy = i / kN + dy * t + dx * e;
            within |= in(cx, cy) && Ledge(at(cx, cy));
          }
        votes[area[i]][0]++, firm[area[i]][within ? 3 : 0] += at(i % kN, i / kN) != 0x20;
      }
      if (edge && in(x, y) && area[y * kN + x] >= 0) {
        join(area[i], area[y * kN + x]);
        if (edge >= 2 && area[y * kN + x] != area[i] && way < 0) upper[area[i]] = 1;
        if (area[y * kN + x] != area[i] && !rail_side[i] && !rail_side[y * kN + x]) {  // nobody jumps over such a rail
          if (way > 0) jumps.push_back({ area[i], area[y * kN + x], n - 1, at(x, y) == 0x20 });
          if (way > 0) falls[area[i]]++, falls_by[area[i]] = std::max(falls_by[area[i]], n - 1);
          if (way < 0) rises[area[i]]++;
        }
      }
    }
  }
  for (int i = 0; i < kN * kN; i++)  // both levels side by side
    if (area[i] >= 0 && i % kN + 1 < kN) join(area[i], area[i + 1]);
  for (int i = 0; i + kN < kN * kN; i++) join(area[i], area[i + kN]);
  for (int i = 0; i < areas; i++) group[i] = root(i);
  drop.assign(areas, 0), ledge.assign(areas, 0);
  for (int i = 0; i < areas; i++) {
    int best = 0;
    for (int n = 2; n < 6; n++)
      if (votes[i][n] > votes[i][best ? best : 2] || (best == 0 && votes[i][n] > 0)) best = n;
    ledge[i] = best;
  }
  std::vector<int> size_of(areas, 0);
  for (int i = 0; i < kN * kN; i++) if (area[i] >= 0) size_of[area[i]]++;
  // A small area surrounded by another one lies on top of a platform, unless there is solid rock around it.
  raised.assign(areas, 0), on_island.assign(kN * kN, 0);
  std::vector<int> owner(area);  // things and steps count with the floor beside them
  for (int turn = 0; turn < 16; turn++) {
    std::vector<int> next(owner);
    for (int i = 0; i < kN * kN; i++) {
      if (owner[i] >= 0 || (kind[i] != kThing && kind[i] != kSteps)) continue;
      for (int k = 0; k < 4; k++) {
        const int nx = i % kN + (k == 0) - (k == 1), ny = i / kN + (k == 2) - (k == 3);
        if (in(nx, ny) && owner[ny * kN + nx] >= 0) next[i] = owner[ny * kN + nx];
      }
    }
    owner = next;
  }
  auto surround = [&](int g) {
    std::vector<uint8_t> seen(kN * kN, 0);
    std::vector<int> open_cells;
    auto go = [&](int i) { if (!seen[i] && (owner[i] < 0 || group[owner[i]] != g)) seen[i] = 1, open_cells.push_back(i); };
    for (int k = 0; k < kN; k++) go(k), go(k * kN), go(k * kN + kN - 1), go((kN - 1) * kN + k);
    for (size_t q = 0; q < open_cells.size(); q++) {
      const int x = open_cells[q] % kN, y = open_cells[q] / kN;
      for (int k = 0; k < 4; k++) {
        const int nx = x + (k == 0) - (k == 1), ny = y + (k == 2) - (k == 3);
        if (in(nx, ny)) go(ny * kN + nx);
      }
    }
    // Every piece of it for itself.
    for (int i = 0; i < kN * kN; i++) {
      auto mine = [&](int c) { return !seen[c] && (kind[c] == kWall || kind[c] == kDoor || kind[c] == kOut || (owner[c] >= 0 && group[owner[c]] != g)); };
      if (!mine(i)) continue;
      std::vector<int> piece(1, i);
      seen[i] = 1;
      bool rock = false, ledges = false;
      int x0 = kN, x1 = 0, y0 = kN, y1 = 0, floors = 0;
      for (size_t q = 0; q < piece.size(); q++) {
        const int x = piece[q] % kN, y = piece[q] / kN;
        rock |= kind[piece[q]] == kOut, ledges |= Ledge(at(x, y)), floors += area[piece[q]] >= 0;
        x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = std::max(y1, y);
        for (int k = 0; k < 4; k++) {
          const int nx = x + (k == 0) - (k == 1), ny = y + (k == 2) - (k == 3);
          if (in(nx, ny) && mine(ny * kN + nx)) seen[ny * kN + nx] = 1, piece.push_back(ny * kN + nx);
        }
      }
      if (ledges || (rock && (x1 - x0 > 22 || y1 - y0 > 22 || floors > 40))) continue;
      // The slope in the corner of a pit has the lower floor on two sides and the upper one on the other two.
      bool below = floors == 0, upper = false;
      for (int c : piece) {
        below &= low[c] != 0;
        for (int k = 0; k < 4; k++) {
          const int nx = c % kN + (k == 0) - (k == 1), ny = c / kN + (k == 2) - (k == 3), j = ny * kN + nx;
          upper |= in(nx, ny) && !low[j] && (kind[j] == kFloor || kind[j] == kThing);
        }
      }
      if (below && upper) continue;
      for (int c : piece) {
        on_island[c] = 1;
        if (area[c] >= 0) raised[area[c]] = 1, moved.push_back({ area[c], g });
      }
    }
  };
  std::vector<int> groups(group);
  std::sort(groups.begin(), groups.end()), groups.erase(std::unique(groups.begin(), groups.end()), groups.end());
  for (int g : groups) surround(g);
  for (const auto &p : moved) group[p.first] = p.second;
  // It only is lower if there is another floor beyond that ledge. Else the wall has a ledge in the middle.
  std::vector<uint8_t> down(areas, 1);  // or stairs lead down to it
  auto sunken = [&](int i) { return ledge[i] && !(falls[i] > 8 && firm[i][ledge[i]] < 12) && votes[i][ledge[i]] * 2 >= votes[i][0] && (firm[i][ledge[i]] * 2 >= firm[i][0] || down[i]); };
  {
    std::vector<uint8_t> next(areas, 0);
    for (const auto &p : stairs) if (sunken(p.first) && !sunken(p.second)) next[p.first] = 1;
    down = next;
  }
  for (const auto &p : stairs)
    if (sunken(p.first) && !sunken(p.second)) upper[p.first] = 1;
  for (const auto &p : beside)  // a bridge with rails across it
    if (sunken(p.first) && !sunken(p.second) && size_of[p.second] > 16) upper[p.first] = 1;
  // Part of a sunken floor that a rail fences off lies as low as the rest of it.
  for (int i = 0; i < kN * kN; i++) {
    if (area[i] < 0 || !sunken(area[i]) || upper[area[i]]) continue;
    if (std::any_of(stairs.begin(), stairs.end(), [&](const auto &p) { return p.first == area[i]; })) continue;  // steps lead up to it
    for (int k = 0; k < 4; k++) {
      const int dx = (k == 0) - (k == 1), dy = (k == 2) - (k == 3), x = i % kN + 2 * dx, y = i / kN + 2 * dy;
      if (!in(x, y) || kind[i + dy * kN + dx] != kThing || at(x - dx, y - dy) != 0x02) continue;
      const int other = area[y * kN + x];
      if (other >= 0 && other != area[i] && sunken(other) && upper[other] && ledge[other] == ledge[area[i]]) upper[area[i]] = 1;
    }
  }
  for (int i = 0; i < areas; i++)
    if (sunken(i) && upper[i]) drop[i] = ledge[i];
  // All of a cave can lie behind such a ledge, with nothing above it. Then its floor is the lower one too.
  std::vector<uint8_t> level(areas, 0);
  for (int i = 0; i < areas; i++) level[group[i]] |= drop[i] > 0 || raised[i] || (size_of[i] > 16 && !(ledge[i] == 3 && votes[i][3] > votes[i][0] && firm[i][3] >= firm[i][0]));
  for (int i = 0; i < areas; i++)
    if (!level[group[i]]) drop[i] = ledge[i];
  bank.assign(areas, 0);
  if (getenv("PLAN")) for (int i = 0; i < areas; i++) fprintf(stderr, "votes %d: %d | %d %d %d %d upper %d falls %d by %d rises %d firm %d of %d\n", i, votes[i][0], votes[i][1], votes[i][2], votes[i][3], votes[i][4], upper[i], falls[i], falls_by[i], rises[i], firm[i][ledge[i]], firm[i][0]);
  // How wide the slopes are around a floor one can jump down from on several sides.
  lift.assign(areas, 0);
  for (int i = 0; i < areas; i++)
    if (falls[i] > rises[i]) lift[i] = std::min(falls_by[i], 5);
  // The floor of the lower layer, if there is anything above it.
  std::vector<uint8_t> below(areas, 0), above(areas, 0);
  for (int i = 0; i < kN * kN; i++)
    if (area[i] >= 0) (low[i] ? below[area[i]] : above[group[area[i]]]) = 1;
  for (int i = 0; i < areas; i++)
    if (below[i] && above[group[i]]) drop[i] = std::max(drop[i], 3);
  for (int i = 0; i < areas; i++) bank[i] = sunken(i) ? ledge[i] : 0;
  std::vector<int> pits(areas, 0), size(areas, 0), lowest(areas, 0);
  for (int i = 0; i < kN * kN; i++)
    if (area[i] >= 0) pits[area[i]] += at(i % kN, i / kN) == 0x20, size[area[i]]++;
  // Where one jumps down it is lower, whatever the walls say.
  for (int turn = 0; turn < 3; turn++)
    for (const Fall &f : jumps)
      if (!(pits[f.low] && pits[f.low] < size[f.low] && (f.pit || !sunken(f.low))) && falls[f.low] < rises[f.low] && drop[f.low] <= drop[f.high]) drop[f.low] = drop[f.high] + std::min(f.wide, 3);
  // A pit lies as low as the lowest floor.
  for (int i = 0; i < areas; i++) lowest[group[i]] = std::max(lowest[group[i]], drop[i]);
  for (int i = 0; i < areas; i++)
    if (pits[i] == size[i]) drop[i] = lowest[group[i]];
  // A platform stands on the floor around it.
  for (int turn = 0; turn < 2; turn++)
    for (int i = 0; i < areas; i++) {
      if (!raised[i]) continue;
      std::vector<uint8_t> been(kN * kN, 0);
      std::vector<int> way;
      for (int c = 0; c < kN * kN; c++) if (area[c] == i) been[c] = 1, way.push_back(c);
      int found = -1;
      for (size_t q = 0; q < way.size() && found < 0; q++)
        for (int k = 0; k < 4; k++) {
          const int x = way[q] % kN + (k == 0) - (k == 1), y = way[q] / kN + (k == 2) - (k == 3), c = y * kN + x;
          if (!in(x, y) || been[c]) continue;
          if (on_island[c]) been[c] = 1, way.push_back(c);
          else if (area[c] >= 0 && !raised[area[c]]) found = area[c];
        }
      if (found >= 0) drop[i] = drop[found];
    }
  // A piece of floor with nothing but a thin rail around it is only fenced off: it is no platform.
  // With a broad rim and steps that lead up to it, it is a platform, but one step high at most.
  framed.assign(areas, 0);
  for (int i = 0; i < areas; i++) {
    int other = -1, cells = 0, steps = 0, broad = 0, backs = 0, wings = 0, deep = 0;
    bool rim = size[i] > 0 && !raised[i];
    for (int c = 0; c < kN * kN && rim; c++) {
      if (area[c] != i) continue;
      for (int k = 0; k < 4 && rim; k++) {
        const int dx = (k == 0) - (k == 1), dy = (k == 2) - (k == 3);
        int x = c % kN + dx, y = c / kN + dy, n = 0;
        if (in(x, y) && area[y * kN + x] == i) continue;
        if (dy < 0 && in(x, y) && (kind[y * kN + x] == kWall || kind[y * kN + x] == kDoor)) { backs++; continue; }  // it stands against the wall in the north
        while (in(x, y) && (kind[y * kN + x] == kThing || kind[y * kN + x] == kSteps)) steps += kind[y * kN + x] == kSteps, x += dx, y += dy, n++;
        if (n && in(x, y) && area[y * kN + x] == i) continue;  // something that stands on it
        if (n && dy < 0 && in(x, y) && kind[y * kN + x] == kWall) { backs++; continue; }  // a chest at that wall
        if (n && dx && in(x, y) && kind[y * kN + x] == kWall) { wings |= dx < 0 ? 1 : 2; continue; }  // its rim touches the wall on this side
        deep = std::max(deep, n);
        rim = n > 0 && n < (dy > 0 ? 10 : 6) && in(x, y) && area[y * kN + x] >= 0 && (other < 0 || other == area[y * kN + x]);  // pots may stand in front of it
        if (rim) other = area[y * kN + x], broad += n > 1, wings |= dx < 0 ? 1 : dx > 0 ? 2 : 0;
      }
    }
    if (rim && other >= 0 && below[i] == below[other] && steps && (backs ? wings == 3 : broad > 8 && deep < 5) && size[other] > size[i] && drop[i] < drop[other]) {
      drop[i] = drop[other] - 1, framed[i] = backs ? 2 : 1;
      if (backs) ledge[i] = ledge[other], bank[i] = bank[other];  // the wall behind it is the wall of the floor around it
      if (getenv("STAIRS") && backs) fprintf(stderr, "DAIS %d, %d cells\n", i, size[i]);
    }
    other = -1;
    bool fenced = size[i] > 0 && !raised[i];
    for (int c = 0; c < kN * kN && fenced; c++) {
      if (area[c] != i) continue;
      cells++;
      for (int k = 0; k < 4 && fenced; k++) {
        const int dx = (k == 0) - (k == 1), dy = (k == 2) - (k == 3), x = c % kN + dx, y = c / kN + dy;
        if (in(x, y) && area[y * kN + x] == i) continue;
        fenced = in(x, y) && kind[y * kN + x] == kThing && in(x + dx, y + dy) && area[(y + dy) * kN + x + dx] >= 0 && area[(y + dy) * kN + x + dx] != i;
        if (!fenced) break;
        const int a = area[(y + dy) * kN + x + dx];
        fenced = other < 0 || other == a, other = a;
      }
    }
    if (fenced && other >= 0 && below[i] == below[other] && size[other] > cells) drop[i] = drop[other], ledge[i] = ledge[other], bank[i] = bank[other], lift[i] = lift[other];
  }
  // A bit of floor behind furniture lies as low as the floor in front of it.
  for (const auto &p : beside)
    if (size[p.first] <= 16 && size[p.second] > 16 && drop[p.first] < drop[p.second]) drop[p.first] = drop[p.second], ledge[p.first] = ledge[p.second], bank[p.first] = bank[p.second];
  if (apart) {  // then the steps alone say which floor is higher: all are up, save those at the foot of steps
    for (int i = 0; i < areas; i++) drop[i] = 0;
    for (const auto &f : flights) drop[area[f.second]] = 3;
    for (int i = 0; i < kN * kN; i++)
      if (area[i] >= 0 && pit(i)) drop[area[i]] = 3;
    if (getenv("PLAN")) for (const auto &f : flights) fprintf(stderr, "flight up %d,%d (%d) down %d,%d (%d)\n", f.first % kN, f.first / kN, area[f.first], f.second % kN, f.second / kN, area[f.second]);
  }
}

int RoomPlan::GroupAt(int x, int y, int far) const {
  if (x < 0 || y < 0 || x >= kN || y >= kN) return -1;
  for (int r = 0; r < far; r++)
    for (int dy = -r; dy <= r; dy++)
      for (int dx = -r; dx <= r; dx++) {
        const int cx = x + dx, cy = y + dy;
        if (std::max(std::abs(dx), std::abs(dy)) != r || cx < 0 || cy < 0 || cx >= kN || cy >= kN) continue;
        if (area[cy * kN + cx] >= 0) return group[area[cy * kN + cx]];
      }
  return -1;
}

// All rooms that can be seen: the one Link is in, and on the way into another one both.
// The lake under the bridge, at every other column of its screen: where the drawn water begins and where it ends.
static const uint8_t kCampShore[129] = {
  79, 79, 80, 81, 81, 80, 79, 79, 79, 79, 80, 81, 83, 87, 88, 89, 91, 95, 96, 97, 99, 103,
  104, 105, 107, 111, 112, 113, 113, 112, 111, 111, 111, 111, 112, 113, 115, 119, 120, 121, 123, 127, 128, 129,
  131, 135, 136, 137, 139, 143, 144, 145, 145, 144, 143, 148, 148, 148, 148, 148, 148, 148, 148, 148, 148, 148,
  148, 148, 148, 148, 148, 148, 148, 148, 144, 145, 145, 144, 143, 141, 138, 136, 135, 133, 130, 128, 127, 127,
  127, 127, 128, 129, 129, 128, 127, 125, 122, 120, 119, 117, 114, 112, 111, 109, 106, 104, 103, 101, 98, 96,
  95, 93, 90, 88, 87, 85, 82, 80, 79, 79, 79, 79, 80, 81, 81, 80, 79, 79, 79,
};
static const uint8_t kCampBelow[129] = {
  224, 224, 223, 222, 222, 223, 224, 224, 224, 224, 223, 222, 222, 223, 224, 224, 224, 224, 223, 222, 220, 216,
  215, 214, 214, 215, 216, 216, 216, 216, 215, 214, 214, 215, 216, 216, 216, 216, 215, 214, 214, 215, 216, 216,
  216, 216, 215, 214, 212, 208, 207, 206, 204, 200, 199, 198, 198, 199, 200, 200, 200, 200, 199, 198, 198, 199,
  200, 200, 200, 200, 199, 198, 198, 199, 200, 200, 200, 200, 199, 198, 198, 199, 200, 200, 200, 200, 199, 198,
  198, 199, 200, 202, 205, 207, 208, 210, 213, 215, 216, 218, 221, 223, 224, 224, 224, 224, 223, 222, 222, 223,
  224, 224, 224, 224, 223, 222, 222, 223, 224, 224, 224, 224, 223, 222, 222, 223, 224, 224, 224,
};

void Terrain::BuildRoom(const Hd2dScene &s) {
  lintels_.clear();
  const int n = w_ * h_;
  attr_.assign(s.attr, s.attr + n), from_.assign(n, -1);
  kind_.assign(n, kFlat);
  ground_.assign((w_ + 1) * (h_ + 1), 0), sea_ = ground_;
  deck_.assign(n, -1), stage_.assign(n, -1), ladder_.assign(n, -1), bank_.assign(n, -1);
  afloat_.assign(n, 0), sky_.assign(n, 0);
  spare_.clear();
  abyss_ = yard_ = -1;
  room_low_.assign(n, 0), room_high_.assign(n, 0), room_door_.assign(n, 2), room_under_.assign(n, kNoFloor), room_step_.assign(n, 0);
  std::vector<std::vector<Vertex>> rows[2];
  for (auto &r : rows) r.resize(h_);
  around_ = -1, around_h_ = 0, lid_h_ = 0, open_sky_ = false, skull_pots_.clear();
  open_.assign(n * 64, 0);
  for (int k = 0; k < s.num_rooms; k++) {
    verts_.clear();
    tubs_.clear();
    BuildOneRoom(s, s.rooms[k]);
    LeanTubs();
    for (const Vertex &p : verts_) around_h_ = std::min(around_h_, p.y - 2);
    for (int layer = 0; layer < 2; layer++)
      for (int y = 0; y < h_; y++)
        PressTubs(&rows[layer][y], verts_.data() + row_start_[layer + 1][y], verts_.data() + row_start_[layer + 1][y + 1]);
  }
  verts_.clear();
  // Around the rooms lies the pattern that the game draws there, below everything else.
  if (s.num_rooms && around_ >= 0) {
    const float u = (around_ % w_) * kCell, v = (around_ / w_) * kCell;
    const int more = 48;  // it goes on beyond the map
    for (int y = -more; y < h_ + more; y += 2) {
      for (int x = -more; x < w_ + more; x += 4) {
        auto at = [&](int px, int py) { return Vertex{ x0_ + x * kCell + px, around_h_, y0_ + y * kCell + py + around_h_, u + px, v + py, 0, 1, 0, kMatSky, 0, u, v, u + 32, v + 16 }; };
        Quad(at(0, 0), at(0, 16), at(32, 16), at(32, 0));
      }
      std::vector<Vertex> &row = rows[0][std::min(std::max(y, 0), h_ - 1)];
      row.insert(row.end(), verts_.begin(), verts_.end()), verts_.clear();
    }
  }
  if (s.num_rooms && around_ >= 0 && !open_sky_) EmitLid(s, rows[0]);
  for (int layer = 0; layer < 2; layer++) {
    row_start_[layer + 1].assign(1, (int)verts_.size());
    for (int y = 0; y < h_; y++) {
      verts_.insert(verts_.end(), rows[layer][y].begin(), rows[layer][y].end());
      row_start_[layer + 1].push_back((int)verts_.size());
    }
  }
  // Floor and walls may be drawn higher than built, see the wall angle in the settings. Things keep their shape.
  for (size_t i = 0; i + 2 < verts_.size(); i += 3) {
    const float m = verts_[i].material;
    if (verts_[i].own == 0 && (m < 0 || (m >= kMatObject && m < kMatSprite))) KeepShape(&verts_[i], 3);
  }
}

// One ground for each triangle, or a rail at the edge of a bridge would be torn down to the floor below: the higher one.
void Terrain::KeepShape(Vertex *v, size_t count) const {
  for (size_t i = 0; i + 2 < count; i += 3) {
    float under = -1e9f;
    for (size_t k = i; k < i + 3; k++) under = std::max(under, GroundAt(v[k].x, v[k].z - GroundAt(v[k].x, v[k].z)));
    for (size_t k = i; k < i + 3; k++) v[k].own = v[k].y - under;
  }
}

// The pattern once more at the height of the walls, everywhere but above the rooms. They are sunk into it.
// Pots get lifted or break. Below them the floor is already there, it only has to show its own drawing.
bool Terrain::ClearRoom(const Hd2dScene &s, std::vector<std::pair<int, int>> *changed) {
  if (seen_rooms_.size() != sizeof(Hd2dRoom) * s.num_rooms || memcmp(seen_rooms_.data(), s.rooms, seen_rooms_.size())) return refused_ = 21, false;
  std::vector<int> cut, pots;
  for (int i = 0; i < w_ * h_; i++) {
    if (s.words[i] == seen_words_[i] && s.attr[i] == seen_attr_[i]) continue;
    if (cut.size() >= 64 || s.attr[i] != 0) return refused_ = 22, false;  // e.g. a switch
    cut.push_back(i);
  }
  auto gone = [&](int i) { return std::find(cut.begin(), cut.end(), i) != cut.end(); };
  for (int i : cut) {
    if ((seen_words_[i] & 0xc3ff) != 0x128) continue;
    if (i % w_ + 1 >= w_ || i / w_ + 1 >= h_ || (seen_words_[i + 1] & 0xc3ff) != 0x4128 || (seen_words_[i + w_] & 0xc3ff) != 0x138 || (seen_words_[i + w_ + 1] & 0xc3ff) != 0x4138) return refused_ = 23, false;
    if (!gone(i + 1) || !gone(i + w_) || !gone(i + w_ + 1)) return refused_ = 24, false;
    pots.push_back(i);
  }
  if (pots.empty() || pots.size() * 4 != cut.size()) return refused_ = 25, false;
  // First look whether everything is where it should be, then change it.
  std::vector<std::pair<int, int>> away, floor;  // floor: first vertex of a triangle, its cell
  for (int c : pots) {
    const float u = c % w_ * kCell, v = c / w_ * kCell;
    const size_t before = away.size();
    for (int k = row_start_[2][c / w_]; k < row_start_[2][c / w_ + 1]; k += 3) {
      bool of_it = true;
      for (int m = 0; m < 3; m++) {
        const Vertex &p = verts_[k + m];
        of_it &= p.material == kMatObject && p.u >= u && p.u <= u + 16 && p.v >= v && p.v <= v + 16 && p.x >= x0_ + u - 1 && p.x <= x0_ + u + 17;
      }
      if (of_it) away.push_back({ k, k + 3 });
    }
    if (away.size() == before) return refused_ = 26, false;
    for (int part = 0; part < 4; part++) {
      const int i = c + (part & 1) + (part >> 1) * w_;
      const float left = x0_ + i % w_ * kCell, top = y0_ + i / w_ * kCell;
      int found = 0;
      for (int k = row_start_[1][i / w_]; k < row_start_[1][i / w_ + 1]; k += 3) {
        bool on_it = true;
        for (int m = 0; m < 3; m++) {
          const Vertex &p = verts_[k + m];
          const float y = p.z - p.y;
          on_it &= p.material == kMatGround && p.ny > 0.99f && p.x >= left && p.x <= left + kCell && y >= top && y <= top + kCell;
        }
        if (on_it) floor.push_back({ k, i }), found++;
      }
      if (found != 2) return refused_ = 27, false;  // the floor is not that simple here
    }
  }
  for (const auto &t : away) {
    for (int k = t.first; k < t.second; k++) verts_[k] = verts_[t.first];  // no area, nothing to see
    if (!changed->empty() && changed->back().second == t.first) changed->back().second = t.second;
    else changed->push_back(t);
  }
  for (const auto &t : floor) {
    const float u = t.second % w_ * kCell, v = t.second / w_ * kCell;
    for (int k = t.first; k < t.first + 3; k++) {
      Vertex &p = verts_[k];
      p.u = p.x - x0_, p.v = p.z - p.y - y0_, p.u0 = u, p.v0 = v, p.u1 = u + kCell, p.v1 = v + kCell;
    }
    changed->push_back({ t.first, t.first + 3 });
  }
  for (int i : cut) attr_[i] = s.attr[i], seen_words_[i] = s.words[i], seen_attr_[i] = s.attr[i];
  return true;
}

void Terrain::EmitLid(const Hd2dScene &s, std::vector<std::vector<Vertex>> &rows) {
  const int W = w_ * 8, more = 48;
  const float u = (around_ % w_) * kCell, v = (around_ / w_) * kCell;
  auto put = [&](float x0, float z0, float x1, float z1, float h, float material, float px, float py, float see) {
    auto at = [&](float x, float z) { return Vertex{ x0_ + x, h, y0_ + z, u + x - px, v + z - py, see, 1, 0, material, 0, u, v, u + 32, v + 16 }; };
    Quad(at(x0, z0), at(x0, z1), at(x1, z1), at(x1, z0));
  };
  auto flush = [&](float z) {
    std::vector<Vertex> &row = rows[std::min(std::max((int)((z - lid_h_) / kCell), 0), h_ - 1)];
    row.insert(row.end(), verts_.begin(), verts_.end()), verts_.clear();
  };
  // Blocks of rock inside of a room have their own drawing on top, which repeats every two cells. It goes on over their walls.
  std::vector<int8_t> rock(w_ * h_, 0);
  std::vector<int> queue;
  int rock_at = -1;
  for (int i = 0; i < w_ * h_; i++)
    if (attr_[i] == kHd2dAttr_Rock) {
      rock[i] = 1, queue.push_back(i);
      if (rock_at < 0 && i % w_ % 2 == 0 && i / w_ % 2 == 0) rock_at = i;
    }
  auto outside = [&](int i) { return s.words[i] == 0 || (attr_[i] == 1 && s.words[i] == s.words[around_ + (i % w_ - around_ % w_ & 3) + (i / w_ - around_ / w_ & 1) * w_]); };
  for (int c : queue)
    for (int k = 0; k < 49; k++) {
      const int x = c % w_ + k % 7 - 3, y = c / w_ + k / 7 - 3;
      if (x >= 0 && y >= 0 && x < w_ && y < h_ && !outside(y * w_ + x)) rock[y * w_ + x] = 1;
    }
  // Where it meets the outer wall it ends like that one.
  auto on_rock = [&](int px, int py) {
    const int row = py / 8 * w_;
    return rock_at >= 0 && rock[row + px / 8] && !outside(row + std::min(px + 14, W - 1) / 8) && !outside(row + std::max(px - 14, 0) / 8);
  };
  const float ru = (rock_at % w_) * kCell, rv = (rock_at / w_) * kCell;
  std::vector<uint8_t> south(W * h_ * 8);  // how far south of the edge each pixel is, 33: further than that
  for (int k = 0; k < W * h_ * 8; k++) south[k] = open_[k] ? 0 : k < W ? 33 : std::min(south[k - W] + 1, 33);
  for (int ty = -more * 8; ty < (h_ + more) * 8; ty += 16) {
    for (int tx = -more * 8; tx < (w_ + more) * 8; tx += 32) {
      const bool on_map = tx >= 0 && ty >= 0 && tx < W && ty < h_ * 8;
      bool plain = true;  // nothing but the lid here, as almost everywhere
      for (int y = 0; y < 16 && on_map && plain; y++)
        for (int x = 0; x < 32; x++) plain &= south[(ty + y) * W + tx + x] == 33;
      for (int k = 0; k < 8 && on_map && plain && rock_at >= 0; k++) plain = !rock[(ty / 8 + k / 4) * w_ + tx / 8 + k % 4];
      if (plain) {
        put(tx, ty, tx + 32, ty + 16, lid_h_, kMatLid, tx, ty, 0);
        continue;
      }
      // South of a room one looks through it at the wall below: 1. The number says how far south of the edge a pixel is, up to 32. Holes: 99.
      auto hole = [&](int x, int y) {
        const int at = (ty + y) * W + tx + x;
        if (open_[at]) return 99;
        if (on_rock(tx + x, ty + y)) return 1000 + (x >> 4) * 100;
        return south[at] <= 32 ? (int)south[at] : 0;
      };
      int kinds[16][32];
      for (int k = 0; k < 512; k++) kinds[k >> 5][k & 31] = hole(k & 31, k >> 5);
      // Rows of pixels that look the same become one piece.
      for (int y0 = 0; y0 < 16;) {
        int y1 = y0 + 1;
        auto same = [&](int y) { for (int x = 0; x < 32; x++) if (kinds[y][x] != kinds[y0][x]) return false; return true; };
        while (y1 < 16 && same(y1)) y1++;
        for (int x = 0; x < 32;) {
          int e = x;
          const int what = kinds[y0][x];
          while (e < 32 && kinds[y0][e] == what) e++;
          if (what >= 1000) {
            const float bx = tx + what / 100 % 10 * 16;
            auto at = [&](float px, float py) { return Vertex{ x0_ + tx + px, lid_h_, y0_ + ty + py, ru + tx + px - bx, rv + py, 0, 1, 0, kMatGround, 0, ru, rv, ru + 16, rv + 16 }; };
            Quad(at(x, y0), at(x, y1), at(e, y1), at(e, y0));
          }
          if (what < 99) put(tx + x, ty + y0, tx + e, ty + y1, lid_h_, kMatLid, tx, ty, (float)what);
          x = e;
        }
        y0 = y1;
      }
    }
    flush(ty);
  }
}

// (x, y): where the way meets the floor, at its western or northern side; (dx, dz): from the room into the wall.
// The game draws every doorway alike, only turned: an opening 16 deep and a pixel wider than the way on both sides,
// and around it the frame, 21 deep, which is narrower at the floor than at its far end.
void Terrain::AddTub(float x, float y, float width, float dx, float dz, bool stairs, bool gable, float lintel) {
  Tub t{ 1e9f, 1e9f, -1e9f, -1e9f, dx, dz, {}, x, y, width, stairs, lintel, {}, {} };
  const float open[4][2] = { { -1, lintel }, { width + 1, lintel }, { width + 1, 0 }, { -1, 0 } };
  const float foot = dz ? 5 : 8;  // the posts of a doorway at the side are redrawn and keep their width
  const float top = gable ? 25 : lintel + 5;
  const float frame[4][2] = { { -8, top }, { width + 8, top }, { width + foot, 0 }, { -foot, 0 } };
  auto edges = [&](const float (&local)[4][2], float (&line)[4][3]) {
    float c[4][2], cu = 0, cv = 0;
    for (int k = 0; k < 4; k++) {
      c[k][0] = x + (dz ? local[k][0] : dx * local[k][1]), c[k][1] = y + (dz ? dz * local[k][1] : local[k][0]);
      cu += c[k][0] / 4, cv += c[k][1] / 4;
    }
    for (int k = 0; k < 4; k++) {
      const float *p = c[k], *q = c[(k + 1) & 3];
      float a = p[1] - q[1], b = q[0] - p[0];
      const float len = std::hypot(a, b), side = a * (cu - p[0]) + b * (cv - p[1]) < 0 ? -1.0f : 1.0f;
      a *= side / len, b *= side / len;
      line[k][0] = a, line[k][1] = b, line[k][2] = a * p[0] + b * p[1];
      t.u0 = std::min(t.u0, p[0]), t.u1 = std::max(t.u1, p[0]), t.v0 = std::min(t.v0, p[1]), t.v1 = std::max(t.v1, p[1]);
    }
  };
  edges(open, t.rim), edges(frame, t.frame);
  tubs_.push_back(t);
}

// How the wall of each doorway stands, taken from all of it that is to go back.
void Terrain::LeanTubs() {
  constexpr float kStretch = 1.22f;  // as the renderer raises all heights
  for (Tub &t : tubs_) {
    float n[3] = { 0, 0, 0 };
    for (size_t i = 0; i + 2 < verts_.size(); i += 3) {
      const Vertex *v = &verts_[i];
      const float u0 = std::min({ v[0].u, v[1].u, v[2].u }), u1 = std::max({ v[0].u, v[1].u, v[2].u }), w0 = std::min({ v[0].v, v[1].v, v[2].v }), w1 = std::max({ v[0].v, v[1].v, v[2].v });
      const bool flat = std::fabs(v[0].y - v[1].y) < 0.1f && std::fabs(v[0].y - v[2].y) < 0.1f;
      if (flat || (v[0].material != kMatGround && v[0].material != kMatSouth) || u1 <= t.u0 || u0 >= t.u1 || w1 <= t.v0 || w0 >= t.v1) continue;
      const float a[3] = { v[1].x - v[0].x, (v[1].y - v[0].y) * kStretch, v[1].z - v[0].z }, b[3] = { v[2].x - v[0].x, (v[2].y - v[0].y) * kStretch, v[2].z - v[0].z };
      const float c[3] = { a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0] };
      const float sign = c[1] - c[0] * t.dx - c[2] * t.dz < 0 ? -1.0f : 1.0f;  // out of the wall: up or to the floor
      for (int k = 0; k < 3; k++) n[k] += c[k] * sign;
    }
    const float len = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    for (int k = 0; k < 3; k++) t.n[k] = len < 1 ? 0 : n[k] / len;
  }
}

// The walls are cut along the lines of each tub, and what lies inside of its rim goes back into the wall,
// straight into it however steep it stands: four slanted sides and a flat bottom.
void Terrain::PressTubs(std::vector<Vertex> *out, const Vertex *begin, const Vertex *end) const {
  constexpr float kRim = 0.1f, kDeep = 11, kRaise = 4;  // the sides go straight back, to the bottom; the frame stands before the wall
  constexpr int kSill = 2;  // the edge of the opening at the floor
  constexpr float kStretch = 1.22f;  // as the renderer raises all heights
  if (tubs_.empty()) return void(out->insert(out->end(), begin, end));
  auto wall = [](float m) { return m == kMatGround || m == kMatSouth; };
  std::vector<Vertex> todo(begin, end), done;
  for (const Tub &t : tubs_) {
    auto inside = [&](const Vertex *v) {
      const float u0 = std::min({ v[0].u, v[1].u, v[2].u }), u1 = std::max({ v[0].u, v[1].u, v[2].u }), w0 = std::min({ v[0].v, v[1].v, v[2].v }), w1 = std::max({ v[0].v, v[1].v, v[2].v });
      const bool flat = std::fabs(v[0].y - v[1].y) < 0.1f && std::fabs(v[0].y - v[2].y) < 0.1f;
      return !flat && wall(v[0].material) && u1 > t.u0 && u0 < t.u1 && w1 > t.v0 && w0 < t.v1;
    };
    if (!t.n[0] && !t.n[1] && !t.n[2]) continue;
    const float *n = t.n;
    // The inside goes level into the wall, its floor stays at the height of the room's.
    const float flat = std::hypot(n[0], n[2]), deepx = flat > 0.01f ? n[0] / flat : n[0], deepz = flat > 0.01f ? n[2] / flat : n[2];
    // Cut along the edges of the opening, of its bottom and of the frame, and the creases in the corners.
    float lines[27][3];
    for (int k = 0; k < 4; k++) {
      const float *p = t.rim[k], *q = t.rim[(k + 1) & 3], *f = t.frame[k];
      for (int m = 0; m < 3; m++) lines[k][m] = p[m] - q[m], lines[4 + k][m] = lines[8 + k][m] = p[m], lines[12 + k][m] = lines[16 + k][m] = f[m];
      lines[8 + k][2] += kRim, lines[16 + k][2] += 1;
    }
    for (int m = 0; m < 3; m++) lines[20][m] = t.rim[kSill][m];
    lines[20][2] += 2;
    for (int m = 0; m < 3; m++) lines[21][m] = t.rim[1][m], lines[22][m] = t.rim[3][m];
    constexpr float kPost = 5.5f;  // the clean stones of the lintel are this wide
    lines[21][2] -= kPost, lines[22][2] -= kPost;
    for (int k = 0; k < 4; k++) {
      for (int m = 0; m < 3; m++) lines[23 + k][m] = t.rim[k][m];
      lines[23 + k][2] -= 1;
    }
    auto from = [](const float (&edge)[4][3], float u, float v, int k) { return edge[k][0] * u + edge[k][1] * v - edge[k][2]; };
    auto least = [&](const float (&edge)[4][3], float u, float v) { return std::min({ from(edge, u, v, 0), from(edge, u, v, 1), from(edge, u, v, 2), from(edge, u, v, 3) }); };
    auto unit = [](float f) { return std::min(std::max(f, 0.0f), 1.0f); };
    done.clear();
    for (size_t i = 0; i + 2 < todo.size(); i += 3) {
      if (!inside(&todo[i])) { done.insert(done.end(), todo.begin() + i, todo.begin() + i + 3); continue; }
      std::vector<std::vector<Vertex>> parts(1, std::vector<Vertex>(todo.begin() + i, todo.begin() + i + 3)), next;
      for (const auto &l : lines) {
        next.clear();
        for (const auto &p : parts) {
          std::vector<Vertex> half[2];
          for (size_t k = 0; k < p.size(); k++) {
            const Vertex &a = p[k], &b = p[(k + 1) % p.size()];
            const float da = l[0] * a.u + l[1] * a.v - l[2], db = l[0] * b.u + l[1] * b.v - l[2];
            if (da <= 0.001f) half[0].push_back(a);
            if (da >= -0.001f) half[1].push_back(a);
            if ((da > 0.001f && db < -0.001f) || (da < -0.001f && db > 0.001f)) {
              Vertex c = a;
              const float f = da / (da - db);
              for (float Vertex::*m : { &Vertex::x, &Vertex::y, &Vertex::z, &Vertex::u, &Vertex::v, &Vertex::nx, &Vertex::ny, &Vertex::nz, &Vertex::own }) c.*m += (b.*m - a.*m) * f;
              half[0].push_back(c), half[1].push_back(c);
            }
          }
          for (const auto &h : half)
            if (h.size() > 2) next.push_back(h);
        }
        parts.swap(next);
      }
      for (auto &p : parts) {
        for (Vertex &q : p) {
          // The frame stands out of the wall; from the wall's own face inside of it the four sides run straight back.
          const float in = least(t.rim, q.u, q.v), raise = kRaise * unit(from(t.rim, q.u, q.v, kSill) / 2);
          const float out = in < 0 ? raise * unit(least(t.frame, q.u, q.v)) * unit(-in) : -(t.stairs ? 5 : kDeep) * unit(in / kRim);  // (no deeper than all steps are seen)
          if (out > 0) q.x += n[0] * out, q.y += n[1] * out / kStretch, q.z += n[2] * out;
          else q.x += deepx * out, q.z += deepz * out;
        }
        float u = 0, v = 0;
        for (const Vertex &q : p) u += q.u / p.size(), v += q.v / p.size();
        const float d[4] = { from(t.rim, u, v, 0), from(t.rim, u, v, 1), from(t.rim, u, v, 2), from(t.rim, u, v, 3) };
        const float in = *std::min_element(d, d + 4), outer = least(t.frame, u, v);
        // At the sides the posts are drawn as steps, which zigzag on a slanted wall: they wear the stones of the lintel.
        const int post = d[1] < 0 ? 1 : d[3] < 0 ? 3 : 0;
        if (t.dx && post && d[0] > 0 && outer > 0)
          for (Vertex &q : p) {  // (where it is now drawn from: q.u is the depth, q.v the place along the wall)
            const float deep = from(t.rim, q.u, q.v, kSill), aside = std::min(-from(t.rim, q.u, q.v, post), t.lintel > 16 ? 3.5f : kPost);
            q.u += t.dx * (t.lintel + aside - deep), q.v = t.v0 + 8 + deep;
          }
        if ((in > 0 && in < kRim) || (in < 0 && outer > 0 && (outer < 1 || in > -1))) {  // a side: the light shows which way it faces
          const float a[3] = { p[1].x - p[0].x, p[1].y - p[0].y, p[1].z - p[0].z }, b[3] = { p[2].x - p[0].x, p[2].y - p[0].y, p[2].z - p[0].z };
          float c[3] = { a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0] };
          const float l = std::sqrt(c[0] * c[0] + c[1] * c[1] + c[2] * c[2]);
          // (a sliver at a corner has no direction of its own worth the name and takes that of the wall)
          const float s = l > 1 ? (c[0] * n[0] + c[1] * n[1] + c[2] * n[2] < 0 ? -1 : 1) / l : 0;
          for (Vertex &q : p) q.nx = s ? c[0] * s : n[0], q.ny = s ? c[1] * s : n[1], q.nz = s ? c[2] * s : n[2], q.material = q.material == kMatSouth ? kMatJambSouth : kMatJamb;
        } else if (in >= kRim && !t.stairs) {
          for (Vertex &q : p) q.material = q.material == kMatSouth ? kMatHollowSouth : kMatHollow;
        }
        // The inside is as dark as the way is drawn, and smooth: drawn steps and dots would bend at its edges.
        if (in > 0 && !(t.stairs && in >= kRim)) {  // (but steps stay where they are seen: at the back)
          const float deep = 12.5f, along = t.width / 2 + 0.5f;
          for (Vertex &q : p) q.u = t.x + (t.dz ? along : t.dx * deep), q.v = t.y + (t.dz ? t.dz * deep : along);
        }
        for (size_t k = 2; k < p.size(); k++) done.insert(done.end(), { p[0], p[k - 1], p[k] });
      }
    }
    todo.swap(done);
  }
  out->insert(out->end(), todo.begin(), todo.end());
}

extern "C" const uint16_t *Dungeon_ObjectTiles(int idx);

void Terrain::BuildOneRoom(const Hd2dScene &s, const Hd2dRoom &room) {
  const size_t first_vert = verts_.size(), first_fire = fires_.size();
  float mid_x = 0, mid_z = 0;  // the middle of the floor, under or over it lies the point the walls run to
  const int mx = room.x, my = room.y, N = RoomPlan::kN;
  RoomPlan plan;
  plan.Make(s.words + my * w_ + mx, s.attr + my * w_ + mx, room.low, w_);

  auto cell = [&](int x, int y) { return (y + my) * w_ + x + mx; };
  auto in = [&](int x, int y) { return x >= 0 && y >= 0 && x < N && y < N; };
  for (const auto &d : plan.dams)
    for (int k = 0; k < 40; k++) attr_[cell(d.first + k % 10, d.second + k / 10)] = attr_[cell(d.first + k % 10, d.second - 2 + (k / 10 & 1))];
  auto kind = [&](int x, int y) { return in(x, y) ? plan.kind[y * N + x] : (uint8_t)RoomPlan::kOut; };
  
  auto shown_area = [&](int a) { return a >= 0 && (plan.group[a] == room.group || plan.group[a] == room.group2 || g_hd2d_dev_zoom > 1); };

  const float tall_top = 4;  // height of such a platform in cells
  if (getenv("PLAN")) {
    for (int a = 0; a < plan.areas; a++) fprintf(stderr, "area %d group %d drop %d lift %d ledge %d raised %d\n", a, plan.group[a], plan.drop[a], plan.lift[a], plan.ledge[a], plan.raised[a]);
    for (int i = 0; i < N * N; i++) fprintf(stderr, "%c%s", plan.on_island[i] ? 'i' : plan.area[i] >= 0 ? 'A' + plan.area[i] % 26 : ".._o#D "[plan.kind[i]], i % N == N - 1 ? "\n" : "");
  }
  auto level = [&](int a) { return kCell * (tall_top * plan.raised[a] - plan.drop[a]); };
  // Things and steps take part in the floor beside them.
  std::vector<int> area(plan.area), inside(N * N, 0);
  std::vector<float> north(N * N, 0), south(N * N, 0);  // height of the northern and of the southern edge
  for (int i = 0; i < N * N; i++)
    if (area[i] >= 0) north[i] = south[i] = level(area[i]);
  for (int turn = 0; turn < 32; turn++) {
    std::vector<int> next(area);
    for (int i = 0; i < N * N; i++) {
      if (area[i] >= 0 || (plan.kind[i] != RoomPlan::kThing && plan.kind[i] != RoomPlan::kSteps)) continue;
      for (int k = 0; k < 4; k++) {
        const int x = i % N + (k == 0) - (k == 1), y = i / N + (k == 2) - (k == 3);
        const int a = in(x, y) ? area[y * N + x] : -1;
        if (a >= 0 && (turn >= 16 || !plan.framed[a]) && (next[i] < 0 || level(a) > level(next[i]))) next[i] = a;  // the rim of a low platform stands on the floor around it
      }
      if (next[i] >= 0) north[i] = south[i] = level(next[i]);
    }
    area = next;
  }
  const std::vector<int> before(area);
  for (int i = 0; i < N * N; i++) {  // the corner of a rail around an abyss stands on the floor like the rest of it
    if (plan.kind[i] != RoomPlan::kThing || area[i] < 0) continue;
    int rails = 0, high = -1, ways = 0;
    for (int k = 0; k < 4; k++) {
      const int x = i % N + (k == 0) - (k == 1), y = i / N + (k == 2) - (k == 3), j = y * N + x;
      if (!in(x, y)) continue;
      if (plan.kind[j] == RoomPlan::kThing && before[j] >= 0) {
        if (level(before[j]) > level(before[i])) rails++, ways |= k < 2 ? 1 : 2;
        if (high < 0 || level(before[j]) > level(before[high])) high = j;
      }
      else if (attr_[cell(x, y)] != 0x20) rails = -9;
    }
    if (rails == 2 && ways == 3) area[i] = before[high], north[i] = south[i] = level(area[i]);
  }
  for (int i = 0; i < N * N; i++) {  // steps lead from one level to the other
    if (plan.kind[i] != RoomPlan::kSteps) continue;
    const int x = i % N;
    int y0 = i / N, y1 = y0;
    while (y0 > 0 && plan.kind[(y0 - 1) * N + x] == RoomPlan::kSteps) y0--;
    while (y1 < N - 1 && plan.kind[(y1 + 1) * N + x] == RoomPlan::kSteps) y1++;
    const int above = y0 > 0 ? area[(y0 - 1) * N + x] : -1, below = y1 < N - 1 ? area[(y1 + 1) * N + x] : -1;
    if (above < 0 || below < 0) continue;
    const float a = level(above), b = level(below), rows = y1 + 1 - y0;
    north[i] = a + (b - a) * (i / N - y0) / rows, south[i] = a + (b - a) * (i / N + 1 - y0) / rows;
  }
  for (int i = 0; i < N * N; i++) {  // what stands beside them follows
    if (plan.kind[i] != RoomPlan::kThing) continue;
    auto railed = [&](int side) { return in(i % N + side, i / N) && plan.kind[i + side] == RoomPlan::kSteps && (attr_[cell(i % N + side, i / N)] == 1 || attr_[cell(i % N + side, i / N)] == 2); };
    if (railed(-1) || railed(1)) continue;  // but not behind their own rail
    // Nor the edge of a platform that runs off to the side: only what is as narrow as the rail of a flight goes with it.
    auto edge = [&](int side) {  // from the steps at this cell + side away from them
      const int x = i % N + side, away = side < 0 ? 1 : -1;
      for (int step = -1; step <= 1; step += 2)
        for (int y = i / N; in(x, y) && plan.kind[y * N + x] == RoomPlan::kSteps; y += step) {
          int n = 0;
          while (n < 3 && in(x + away * (n + 1), y) && plan.kind[y * N + x + away * (n + 1)] == RoomPlan::kThing) n++;
          if (n > 2) return true;
        }
      return false;
    };
    for (int d = 1; d < 3; d++)
      for (int side = -d; side <= d; side += 2 * d)
        if (in(i % N + side, i / N) && plan.kind[i + side] == RoomPlan::kSteps && north[i + side] != south[i + side] && (d == 1 || plan.kind[i + side / 2] == RoomPlan::kThing) && !edge(side)) north[i] = north[i + side], south[i] = south[i + side];
  }
  for (int i = 0; i < N * N; i++) inside[i] = shown_area(area[i]);
  if (around_ < 0) around_ = cell(plan.out_x, plan.out_y);
  for (int i = 0; i < N * N; i++) {
    const int c = cell(i % N, i / N);
    room_high_[c] = north[i], room_low_[c] = south[i], room_door_[c] = plan.kind[i] == RoomPlan::kDoor ? 1 : inside[i] ? 0 : plan.kind[i] == RoomPlan::kWall ? 3 : 2;
    room_step_[c] = plan.kind[i] == RoomPlan::kSteps;
    if (attr_[c] == 0x08 || attr_[c] == 0x09) kind_[c] = kWater;
    else if (inside[i] && plan.kind[i] == RoomPlan::kSteps && north[i] != south[i]) kind_[c] = kStairs;
  }
  open_sky_ |= plan.open_sky;
  auto is_in = [&](int x, int y) { return in(x, y) && inside[y * N + x]; };
  auto island = [&](int x, int y) { return in(x, y) && plan.on_island[y * N + x]; };
  // Statues, pots and the like can stand at the foot of a wall, a part of them drawn over it. The wall goes on behind them.
  std::vector<uint8_t> niche(N * N, 0);
  for (int k = 0; k < 2; k++)
    for (int i = 0; i < N * N; i++) {
      const int x = i % N, y = i / N, dx = 1 - k, dy = k;
      auto thing = [&](int cx, int cy) { return in(cx, cy) && plan.kind[cy * N + cx] == RoomPlan::kThing && inside[cy * N + cx] && !island(cx, cy); };
      auto solid = [&](int cx, int cy) { return in(cx, cy) && !inside[cy * N + cx] && plan.kind[cy * N + cx] == RoomPlan::kWall; };
      if (!thing(x, y) || !solid(x - dx, y - dy)) continue;
      int n = 1;
      while (n < 9 && thing(x + dx * n, y + dy * n)) n++;
      if (n > 8 || !solid(x + dx * n, y + dy * n)) continue;
      for (int side = -1; side <= 1; side += 2) {
        bool wall = true, open = true;
        for (int t = 0; t < n; t++) {
          const int cx = x + dx * t, cy = y + dy * t;
          wall &= solid(cx + dy * side, cy + dx * side), open &= is_in(cx - dy * side, cy - dx * side);
        }
        if (wall && open) for (int t = 0; t < n; t++) niche[(y + dy * t) * N + x + dx * t] = 1;
      }
    }
  // Between a floor and a lower one, and around every sunken floor, runs a slope, as wide as it is drawn.
  // Behind it the walls begin.
  std::vector<uint8_t> flank(N * N, 0), bevel(N * N, 0);  // bevel: the upper edge of the slope runs diagonally through this cell
  std::vector<float> flank_height((N + 1) * (N + 1), 0);
  std::vector<float> abyss(N * N, 0);  // how deep the slopes around an abyss go below its black ground
  std::vector<uint8_t> beside(N * N, 0);  // the slope runs past a higher floor here, bits: east, west, south, north
  {
    std::vector<float> bed(N * N, 0);     // height of the floor, or of the ground of a pit
    std::vector<uint8_t> has(N * N, 0);   // cells with such a height
    std::vector<int> wide(N * N, 0);      // of the slope that belongs to the wall around it
    // A small hole in the floor has its own rim. It does not lower the walls beside it.
    std::vector<uint8_t> chasm(N * N, 0), known(N * N, 0);
    for (int i = 0; i < N * N; i++) {
      auto pit = [&](int c) { return attr_[cell(c % N, c / N)] == 0x20 && !known[c]; };
      if (!pit(i)) continue;
      std::vector<int> piece(1, i);
      known[i] = 1;
      int x0 = N, x1 = 0, y0 = N, y1 = 0;
      for (size_t q = 0; q < piece.size(); q++) {
        const int x = piece[q] % N, y = piece[q] / N;
        x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = std::max(y1, y);
        for (int k = 0; k < 4; k++) {
          const int nx = x + (k == 0) - (k == 1), ny = y + (k == 2) - (k == 3);
          if (in(nx, ny) && pit(ny * N + nx)) known[ny * N + nx] = 1, piece.push_back(ny * N + nx);
        }
      }
      if (x1 - x0 >= 6 || y1 - y0 >= 6) for (int c : piece) chasm[c] = 1;
    }
    for (int i = 0; i < N * N; i++) {
      if (!inside[i] || niche[i] || plan.kind[i] == RoomPlan::kSteps || north[i] != south[i]) continue;
      const bool pit = chasm[i];
      has[i] = 1, bed[i] = north[i];
      if (area[i] < 0) continue;
      if (plan.framed[area[i]] == 2) bed[i] -= kCell;  // the wall behind a low platform goes down to the floor beside it
      if (pit && plan.drop[area[i]] == 0) wide[i] = plan.ledge[area[i]], bed[i] -= kCell * wide[i], abyss[i] = kCell * wide[i];
      else if (plan.drop[area[i]] > 0) wide[i] = plan.bank[area[i]];
    }
    // Blocks can cut a low floor in two, and only one part is known to lie along the wall. The wall beside the
    // other one slopes just the same.
    for (bool again = true; again;) {
      again = false;
      for (int i = 0; i < N * N; i++) {
        if (!has[i] || wide[i] || area[i] < 0 || plan.drop[area[i]] <= 0) continue;
        for (int k = 0; k < 4 && !wide[i]; k++) {
          const int dx = (k == 0) - (k == 1), dy = (k == 2) - (k == 3);
          for (int d = 1; d < 5 && in(i % N + dx * d, i / N + dy * d); d++) {
            const int j = i + d * (dy * N + dx);
            if (plan.kind[j] == RoomPlan::kThing && d < 4) continue;  // across the blocks
            if (has[j] && wide[j] && bed[j] == bed[i] && area[j] >= 0 && plan.drop[area[j]] == plan.drop[area[i]]) wide[i] = wide[j], again = true;
            break;
          }
        }
      }
    }
    auto wall = [&](int x, int y) { return in(x, y) && !island(x, y) && niche[y * N + x] ? true : in(x, y) && !inside[y * N + x] && !island(x, y) && (plan.kind[y * N + x] == RoomPlan::kWall || plan.kind[y * N + x] == RoomPlan::kDoor); };
    std::vector<int> ring;
    std::vector<std::pair<int, float>> behind;  // the walls of higher floors, where the slopes end too
    for (int i = 0; i < N * N; i++) {
      const int x = i % N, y = i / N;
      if (!wall(x, y)) continue;
      // Floors on opposite sides?
      bool between = false;
      for (int k = 0; k < 4 && !between; k++) {
        const int dx = k == 1 ? 0 : 1, dy = k == 0 ? 0 : k == 3 ? -1 : 1;
        float found[2] = { 999, 999 };
        int far = 0;
        for (int s2 = 0; s2 < 2; s2++)
          for (int d = 1; d < 7; d++) {
            const int cx = x + (s2 ? -dx : dx) * d, cy = y + (s2 ? -dy : dy) * d;
            if (!in(cx, cy) || plan.kind[cy * N + cx] == RoomPlan::kOut) break;
            if (has[cy * N + cx]) { found[s2] = bed[cy * N + cx], far += d; break; }
          }
        between = found[0] != 999 && found[1] != 999 && std::fabs(found[0] - found[1]) > 4 && far <= 6;
        if (between && k > 1) {  // diagonally there may just be a corner of the wall behind the slope
          int deep = 99, room = 0;
          for (int c = 0; c < 121; c++) {
            const int cx = x + c % 11 - 5, cy = y + c / 11 - 5, d = std::max(std::abs(cx - x), std::abs(cy - y));
            if (in(cx, cy) && has[cy * N + cx] && wide[cy * N + cx] && d < deep) deep = d, room = wide[cy * N + cx];
          }
          if (room && deep > room) between = false;
        }
      }
      float best = 1e9f;
      int at = -1;
      bool near = false;
      for (int dy = -5; dy <= 5; dy++)
        for (int dx = -5; dx <= 5; dx++) {
          const int j = (y + dy) * N + x + dx, d = std::max(std::abs(dx), std::abs(dy));
          if (!in(x + dx, y + dy) || !has[j] || (at >= 0 && has[j] == 2)) continue;
          const float e = std::sqrt((float)(dx * dx + dy * dy));
          if (e < best || (e == best && bed[j] < bed[at])) best = e, at = j;
          near |= d <= wide[j];
        }
      if (between || (at >= 0 && wide[at] && near)) ring.push_back(i);
      else if (at >= 0 && !wide[at] && best < 6) behind.push_back({ i, bed[at] });
    }
    for (const auto &b : behind) has[b.first] = 2, bed[b.first] = b.second;
    for (int i : ring) flank[i] = 1;
    // Is there a long diagonal edge that bends into the room? Then the slope is nowhere wider than drawn.
    bool jutting = false;
    for (int i = 0; i < N * N && !jutting; i++) {
      const int x = i % N, y = i / N;
      auto on = [&](int cx, int cy, int wx, int wy) { return in(cx, cy) && has[cy * N + cx] == 1 && wide[cy * N + cx] && plan.kind[cy * N + cx] == RoomPlan::kSlope && wall(cx + wx, cy) && wall(cx, cy + wy) && !wall(cx - wx, cy) && !wall(cx, cy - wy); };
      for (int k = 0; k < 4 && !jutting; k++) {
        const int wx = k & 1 ? 1 : -1, wy = k & 2 ? 1 : -1;
        int e = 0;
        while (on(x + wx * e, y - wy * e, wx, wy)) e++;
        if (e < 4 || on(x - wx, y + wy, wx, wy)) continue;
        jutting = !wall(x - wx, y + wy) || !wall(x + wx * e, y - wy * e);
      }
    }
    for (int turn = 0; turn < 4; turn++) {  // no gaps where it meets the higher floor
      std::vector<int> more;
      for (int i = 0; i < N * N; i++) {
        const int x = i % N, y = i / N;
        if (!wall(x, y) || flank[i]) continue;
        bool sunken = false;
        for (int k = 0; k < 81 && !sunken; k++) {
          const int cx = x + k % 9 - 4, cy = y + k / 9 - 4;
          sunken = in(cx, cy) && has[cy * N + cx] == 1 && bed[cy * N + cx] < 0;
        }
        if (!sunken) continue;
        bool higher = !jutting;
        for (int k = 0; k < 81 && !higher; k++) {
          const int cx = x + k % 9 - 4, cy = y + k / 9 - 4;
          higher = in(cx, cy) && has[cy * N + cx] == 1 && bed[cy * N + cx] >= 0;
        }
        if (!higher) continue;
        bool closed = false;
        for (int k = 0; k < 2; k++) {
          int hit = 0, ways = 0;
          for (int s2 = -1; s2 <= 1; s2 += 2)
            for (int d = 1; d < 5; d++) {
              const int cx = x + (k ? 0 : s2 * d), cy = y + (k ? s2 * d : 0), c = cy * N + cx;
              if (!in(cx, cy) || plan.kind[c] == RoomPlan::kOut) break;
              if (inside[c] || flank[c]) { ways++, hit += d; break; }
            }
          closed |= ways == 2 && hit <= 5;
        }
        if (closed) more.push_back(i);
      }
      for (int i : more) flank[i] = 1, has[i] = 0, ring.push_back(i);
    }
    // Beside a dais in a sunken room the wall is drawn as wide as beside the sunken floor: the slope goes on there.
    auto rest = [&](int x, int y, int dx, int dy) {  // cells of wall from here to the outside
      int k = 0;
      while (k < 6 && wall(x + dx * k, y + dy * k) && !flank[(y + dy * k) * N + x + dx * k]) k++;
      return k < 6 && in(x + dx * k, y + dy * k) && plan.kind[(y + dy * k) * N + x + dx * k] == RoomPlan::kOut ? k : 0;
    };
    auto thick = [&](int x, int y, int dx, int dy) {  // the same with the slope
      int k = 0;
      while (k < 9 && wall(x + dx * k, y + dy * k)) k++;
      return k < 9 && in(x + dx * k, y + dy * k) && plan.kind[(y + dy * k) * N + x + dx * k] == RoomPlan::kOut ? k : 0;
    };
    for (bool again = true; again;) {
      again = false;
      std::vector<int> more;
      for (int i = 0; i < N * N; i++) {
        const int x = i % N, y = i / N;
        if (!wall(x, y) || flank[i]) continue;
        bool fold = false;  // the corner of the room between two such slopes
        for (int k = 0; k < 4 && !fold; k++) {
          const int sx = k & 1 ? 1 : -1, sy = k & 2 ? 1 : -1;
          if (!in(x + sx, y) || !in(x, y + sy) || !flank[y * N + x + sx] || !flank[(y + sy) * N + x]) continue;
          const int a = thick(x, y, 0, -sy), b = thick(x, y, -sx, 0);
          fold = a > 2 && b > 2 && a == thick(x + sx, y, 0, -sy) && b == thick(x, y + sy, -sx, 0);
        }
        if (fold) { more.push_back(i); continue; }
        for (int k = 0; k < 8; k++) {
          const int s2 = k & 1 ? 1 : -1, t2 = k & 2 ? 1 : -1, dx = k & 4 ? 0 : s2, dy = k & 4 ? s2 : 0, bx = x + (k & 4 ? t2 : 0), by = y + (k & 4 ? 0 : t2);
          if (!in(bx, by) || !flank[by * N + bx]) continue;
          const int here = rest(x + dx, y + dy, dx, dy);
          if (here < 2 || here != rest(bx + dx, by + dy, dx, dy)) {  // the outermost cells of the slope first
            if (!in(x + dx, y + dy) || !flank[(y + dy) * N + x + dx] || !flank[(by + dy) * N + bx + dx]) continue;
          }
          int d = 1;
          while (d < 5 && wall(x - dx * d, y - dy * d)) d++;
          const int back = (y - dy * d) * N + x - dx * d;
          if (d < 5 && is_in(x - dx * d, y - dy * d) && !flank[back] && !(jutting && wide[back] && d > wide[back])) { more.push_back(i); break; }
        }
      }
      for (int i : more) flank[i] = 1, has[i] = 0, ring.push_back(i), again = true;
    }
    for (int x = 1; x + 1 < N && !jutting; x++)  // the line of a wall that jumps by one cell for a few rows: straighten it
      for (int y = 1; y < N; y++) {
        if (!wall(x, y) || flank[y * N + x] || !(inside[(y - 1) * N + x] || flank[(y - 1) * N + x])) continue;
        int e = y;
        while (e < N && wall(x, e) && !flank[e * N + x]) e++;
        if (e >= N || e - y > 10 || !(inside[e * N + x] || flank[e * N + x])) continue;
        for (int side = -1; side <= 1; side += 2) {
          bool line = true, sloped = false;
          for (int c = y; c < e; c++) line &= (inside[c * N + x - side] || flank[c * N + x - side]) && wall(x + side, c) && !flank[c * N + x + side], sloped |= flank[c * N + x - side];
          line &= wall(x + side, y - 1) && wall(x + side, e);
          if (line && sloped) for (int c = y; c < e; c++) flank[c * N + x] = 1, has[c * N + x] = 0, ring.push_back(c * N + x);
        }
      }
    // Diagonal edges that cut off a corner of the room. Short ones that bend into the room stay as they are.
    std::vector<uint8_t> cut(N * N, 0);
    for (int i = 0; i < N * N; i++) {
      const int x = i % N, y = i / N;
      auto facing = [&](int cx, int cy) {  // where the wall is, as one number
        if (!in(cx, cy) || !has[cy * N + cx] || flank[cy * N + cx] || plan.kind[cy * N + cx] != RoomPlan::kSlope) return 0;
        const int wx = wall(cx + 1, cy) - wall(cx - 1, cy), wy = wall(cx, cy + 1) - wall(cx, cy - 1);
        return wx && wy ? wx * 3 + wy : 0;
      };
      const int way = facing(x, y);
      if (!way) continue;
      const int wx = way > 0 ? 1 : -1, wy = way - wx * 3;
      int ax = x, ay = y, bx = x, by = y;
      while (facing(ax - wx, ay + wy) == way) ax -= wx, ay += wy;
      while (facing(bx + wx, by - wy) == way) bx += wx, by -= wy;
      auto floor = [&](int cx, int cy) { return in(cx, cy) && has[cy * N + cx] && !flank[cy * N + cx]; };
      if (floor(ax - wx, ay) && wall(ax - wx, ay + wy) && floor(bx, by - wy) && wall(bx + wx, by - wy)) cut[i] = 1;
      else if (std::abs(ax - bx) >= 3) cut[i] = 2;  // a long one that bends into the room
    }
    // Along a diagonal edge the slope is as wide as beside it, and its upper edge is diagonal too.
    std::vector<int> kept;
    std::vector<uint8_t> firm(N * N, 0);  // right beside a straight edge
    for (int i : ring) {
      const int x = i % N, y = i / N;
      int far = 99, room = 0;
      bool straight = false;
      for (int k = 0; k < 4; k++) {
        const int dx = (k == 0) - (k == 1), dy = (k == 2) - (k == 3);
        for (int d = 1; d < 9 && in(x + dx * d, y + dy * d); d++) {
          const int cx = x + dx * d, cy = y + dy * d, j = cy * N + cx;
          if (!has[j] || flank[j]) continue;
          if (!cut[j]) straight |= d <= std::max(wide[j], 1);
          else if (d < far) far = d, room = wide[j];
          break;
        }
      }
      if (jutting && !straight) {  // or at a corner that is closer than the diagonal edge
        int near = 1 << 20, line = 1 << 20;
        for (int c = 0; c < 121; c++) {
          const int dx = c % 11 - 5, dy = c / 11 - 5, j = (y + dy) * N + x + dx;
          if (!in(x + dx, y + dy) || !has[j] || flank[j]) continue;
          if (cut[j]) line = std::min(line, dx * dx + dy * dy);
          else if (std::max(std::abs(dx), std::abs(dy)) <= wide[j]) near = std::min(near, dx * dx + dy * dy);
        }
        straight = near < line;
      }
      firm[i] = straight;
      if (straight || far == 99 || room == 0 || far < room) { kept.push_back(i); continue; }
      if (far == room) bevel[i] = 1, kept.push_back(i);
      else flank[i] = 0;
    }
    ring.clear();
    for (int i : kept) {  // what is left over on its own
      const int x = i % N, y = i / N;
      int line = 99, other = 99, beyond = 99, room = 0, bends = 0;
      for (int cy = y - 8; cy <= y + 8; cy++)
        for (int cx = x - 8; cx <= x + 8; cx++) {
          const int j = cy * N + cx, d = std::max(std::abs(cx - x), std::abs(cy - y));
          if (!in(cx, cy) || !has[j] || flank[j]) continue;
          const int wx = wall(cx + 1, cy) - wall(cx - 1, cy), wy = wall(cx, cy + 1) - wall(cx, cy - 1);
          if (!cut[j]) { other = std::min(other, d); continue; }
          if ((x - cx) * wx < 0 || (y - cy) * wy < 0) continue;
          if (d <= line) line = d, beyond = std::min(beyond, std::abs(cx - x) + std::abs(cy - y)), room = wide[j], bends = cut[j] == 2;
        }
      if (bends && firm[i]) { ring.push_back(i); continue; }
      if (line <= other && beyond < 99 && beyond > room) { flank[i] = 0; continue; }
      if (line <= other && beyond == room) bevel[i] = 1;
      if (kept.size() > 1 && !flank[i - 1] && !flank[i + 1] && !flank[i - N] && !flank[i + N]) flank[i] = 0;
      else ring.push_back(i);
    }
    // Where the lower floor lies on a layer of its own the game knows what belongs to it: that is the slope, and
    // all other cells beside it are the wall above.
    {
      bool layers = false;
      for (int i = 0; i < N * N && !layers; i++) layers = room.low[i] && inside[i];
      std::vector<int> exact;
      for (int i = 0; i < N * N && layers; i++) {
        const int x = i % N, y = i / N;
        if (!wall(x, y)) continue;
        bool slanting = bevel[i], beside_low = false, outward = false;
        for (int dy = -5; dy <= 5; dy++)
          for (int dx = -5; dx <= 5; dx++) {
            if (!in(x + dx, y + dy)) continue;
            const int j = (y + dy) * N + x + dx;
            slanting |= plan.kind[j] == RoomPlan::kSlope || cut[j];
            beside_low |= room.low[j] && has[j] == 1 && !flank[j] && !wall(x + dx, y + dy) && std::max(std::abs(dx), std::abs(dy)) <= wide[j];
          }
        if (slanting || Ledge(attr_[cell(x, y)])) continue;
        for (int k = 0; k < 8; k++) {
          const int dx = (k == 0 || k > 5) - (k == 1 || k == 4 || k == 5), dy = (k == 2 || k == 4 || k == 6) - (k == 3 || k == 5 || k == 7);
          for (int d = 1; d < 6 && !outward; d++) {
            const int cx = x + dx * d, cy = y + dy * d;
            if (!in(cx, cy)) { outward = true; break; }
            if (plan.kind[cy * N + cx] == RoomPlan::kOut) outward = true;
            else if (!wall(cx, cy) || room.low[cy * N + cx] || Ledge(attr_[cell(cx, cy)])) break;
          }
        }
        if (room.low[i] && beside_low) flank[i] = 1;
        else if (!room.low[i] && outward) flank[i] = 0;
      }
      // Corners of the slope and the cells beside a passage are marked as plain wall.
      for (int again = 0; again < 4 && layers; again++)
        for (int i = 0; i < N * N; i++) {
          const int x = i % N, y = i / N;
          if (flank[i] || room.low[i] || attr_[cell(x, y)] != 1 || !wall(x, y)) continue;
          int n = 0;
          for (int k = 0; k < 4; k++) {
            const int cx = x + (k == 0) - (k == 1), cy = y + (k == 2) - (k == 3);
            n += in(cx, cy) && flank[cy * N + cx];
          }
          if (n >= 2) flank[i] = 1;
        }
      if (layers) {
        for (int i = 0; i < N * N; i++) if (flank[i]) { exact.push_back(i); if (has[i]) has[i] = 0; }
        ring = exact;
      }
    }
    // Stairs lie in the slope. It rises beside them as if they were not there.
    std::vector<uint8_t> stair(N * N, 0);
    for (int k = 0; k < 2; k++)
      for (int i = 0; i < N * N; i++) {
        const int x = i % N, y = i / N, dx = 1 - k, dy = k;
        auto floor = [&](int cx, int cy) { return in(cx, cy) && has[cy * N + cx] == 1 && !flank[cy * N + cx]; };
        auto sloped = [&](int cx, int cy) { return in(cx, cy) && flank[cy * N + cx]; };
        if (!floor(x, y) || !sloped(x - dx, y - dy)) continue;
        int n = 1;
        while (n < 8 && floor(x + dx * n, y + dy * n)) n++;
        if (n > 7 || !sloped(x + dx * n, y + dy * n)) continue;
        int steps = 0;  // columns with steps: a passage that is much wider only leads to them
        for (int t = 0; t < n; t++) {
          bool here = false;
          for (int e = -3; e <= 3; e++) {
            const int cx = x + dx * t + dy * e, cy = y + dy * t + dx * e;
            here |= in(cx, cy) && plan.kind[cy * N + cx] == RoomPlan::kSteps;
          }
          steps += here;
        }
        if (steps && steps * 2 >= n) for (int t = 0; t < n; t++) stair[(y + dy * t) * N + x + dx * t] = 1;
      }
    for (int i : ring)
      for (int k = 0; k < 4; k++) {
        const int vx = i % N + (k & 1), vy = i / N + (k >> 1);
        auto search = [&](float level, bool other, int *at) {  // the nearest floor, or the nearest at another height
          int best = 99;
          for (int cy = vy - 7; cy <= vy + 6; cy++)
            for (int cx = vx - 7; cx <= vx + 6; cx++) {
              const int j = cy * N + cx;
              if (!in(cx, cy) || !has[j] || flank[j] || stair[j] || (other && std::fabs(bed[j] - level) <= 4)) continue;
              const int d = std::max(std::max(std::max(cx - vx, vx - cx - 1), std::max(cy - vy, vy - cy - 1)), 0);
              if (d < best || (d == best && bed[j] < bed[*at])) best = d, *at = j;
            }
          return best;
        };
        int a = -1, b = -1;
        int da = search(0, false, &a);
        if (a < 0) continue;
        // From a diagonal edge it goes up along the rows and columns, like from the straight ones beside it.
        int line = 99, hit = -1;
        for (int c = 0; c < 8; c++) {
          const int side = c & 1, dir = c >> 1;
          for (int d = 0; d < 9; d++) {
            const int cx = dir == 0 ? vx + d : dir == 1 ? vx - 1 - d : vx - side, cy = dir == 2 ? vy + d : dir == 3 ? vy - 1 - d : vy - side;
            if (!in(cx, cy)) break;
            const int j = cy * N + cx;
            if (!has[j] || flank[j] || stair[j]) continue;
            if (d < line || (d == line && cut[j])) line = d, hit = j;
            break;
          }
        }
        if (hit >= 0 && line > 0 && cut[hit] && std::fabs(bed[hit] - bed[a]) <= 4 && line + 1 > da) da = line + 1, a = hit;
        const int db = search(bed[a], true, &b);
        const float top = std::max(bed[a] + kCell * wide[a], b >= 0 && db < 6 ? bed[b] : -999.0f);
        // At the walls behind it the slope has reached the top.
        bool edge = false, touch = false;
        for (int c = 0; c < 4; c++) {
          const int cx = vx - (c & 1), cy = vy - (c >> 1);
          if (in(cx, cy) && has[cy * N + cx] == 1 && !flank[cy * N + cx]) touch = true;
          else if (wall(cx, cy) && !flank[cy * N + cx]) edge = true;
        }
        float h = bed[a] + kCell * std::min(da, wide[a]);
        if (b >= 0 && !(has[b] == 2 && db > 0 && wide[a] && da <= wide[a]) && da + db <= std::max((int)(std::fabs(bed[a] - bed[b]) / kCell), 1) + 2) h = da + db ? bed[a] + (bed[b] - bed[a]) * da / (da + db) : (bed[a] + bed[b]) / 2;
        if (edge && !touch) h = top;
        flank_height[vy * (N + 1) + vx] = h;
      }
    if (getenv("PLAN")) for (int i = 0; i < N * N; i++) fprintf(stderr, "%c%s", flank[i] ? '+' : inside[i] ? (bed[i] < -30 ? 'W' : bed[i] < 0 ? 'w' : '.') : ".._o#D "[plan.kind[i]], i % N == N - 1 ? "\n" : "");
    for (int i : ring) {
      const int x = i % N, y = i / N;
      for (int k = 0; k < 4; k++) {
        const int dx = (k == 0) - (k == 1), dy = (k == 2) - (k == 3), j = (y + dy) * N + x + dx;
        if (!in(x + dx, y + dy) || has[j] != 1 || flank[j] || !in(x - 2 * dx, y - 2 * dy) || !flank[i - dy * N - dx] || !flank[i - 2 * (dy * N + dx)]) continue;
        // the two ends of the edge, and those of the edges one and two cells before it
        const int v = (y + (dy > 0)) * (N + 1) + x + (dx > 0), w = v + (dx ? N + 1 : 1), back = dy * (N + 1) + dx;
        // Close to that floor it may already bend.
        const float hv = flank_height[v - 2 * back], hw = flank_height[w - 2 * back];
        if (!in(x - 3 * dx, y - 3 * dy) || !flank[i - 3 * (dy * N + dx)] || std::fabs(hv - flank_height[v - 3 * back]) > 0.5f || std::fabs(hw - flank_height[w - 3 * back]) > 0.5f || std::fabs(hv - hw) < 4) continue;
        if (bed[j] < std::max(hv, hw) - 0.5f) continue;
        // That floor goes on beside the lower one.
        const int down = hw < hv ? 1 : -1, px = dx ? 0 : down, py = dx ? down : 0;
        int cx = x, cy = y;
        while (in(cx, cy) && flank[cy * N + cx]) cx += px, cy += py;
        // Beside a bridge lies the lower floor itself. Where steps or another slope follow, the slopes meet in a corner.
        if (!in(cx, cy) || has[cy * N + cx] != 1 || bed[cy * N + cx] > bed[j] - 4) continue;
        if (!in(cx + dx, cy + dy) || has[(cy + dy) * N + cx + dx] != 1 || flank[(cy + dy) * N + cx + dx] || std::fabs(bed[(cy + dy) * N + cx + dx] - bed[j]) > 0.5f) continue;
        flank_height[v] = flank_height[v - back] = hv, flank_height[w] = flank_height[w - back] = hw;
        beside[i] |= 1 << k;
      }
    }
    if (getenv("PLANH")) for (int v = 0; v < (N + 1) * (N + 1); v++) fprintf(stderr, "%4d%s", (int)flank_height[v], v % (N + 1) == N ? "\n" : "");
    for (int i : ring) {
      const int v = i / N * (N + 1) + i % N;
      inside[i] = 1;
      north[i] = std::max(flank_height[v], flank_height[v + 1]), south[i] = std::max(flank_height[v + N + 1], flank_height[v + N + 2]);
      for (int k = 0; k < 81 && area[i] < 0; k++) {
        const int x = i % N + k % 9 - 4, y = i / N + k / 9 - 4;
        if (in(x, y) && plan.area[y * N + x] >= 0 && shown_area(plan.area[y * N + x])) area[i] = plan.area[y * N + x];
      }
      if (area[i] < 0) area[i] = 0;
    }
  }
  // The sides of stairs are drawn into the slope. They go up like the steps between them.
  std::vector<int8_t> cheek(N * N, 0);
  for (int i = 0; i < N * N; i++)
    for (int side = -1; side <= 1 && flank[i]; side += 2)
      if (in(i % N + side, i / N) && plan.kind[i + side] == RoomPlan::kSteps && !flank[i + side] && north[i + side] != south[i + side]) cheek[i] = side;
  auto is_wall = [&](int x, int y) { return !island(x, y) && !(in(x, y) && plan.blank[y * N + x]) && !(in(x, y) && flank[y * N + x]) && (kind(x, y) == RoomPlan::kWall || kind(x, y) == RoomPlan::kDoor); };
  // How many cells of wall there are from here on, and how many of them lead up from a sunken floor.
  auto depth = [&](int x, int y, int dx, int dy, int *ledge) {
    int k = 0;
    *ledge = 0;
    while (k < 12 && is_wall(x + dx * k, y + dy * k)) k++;
    return std::max(k, *ledge);
  };
  std::vector<uint8_t> host(N * N, 0);  // platforms on the visible floor
  std::vector<float> stand(N * N, 0);   // and the height of that floor
  {
    std::vector<int> queue;
    for (int i = 0; i < N * N; i++) {
      const int x = i % N, y = i / N;
      if (island(x, y) && ((is_in(x - 1, y) && !island(x - 1, y)) || (is_in(x + 1, y) && !island(x + 1, y)) || (is_in(x, y - 1) && !island(x, y - 1)) || (is_in(x, y + 1) && !island(x, y + 1)))) {
        host[i] = 1, queue.push_back(i);
        for (int k = 0; k < 4; k++) {
          const int cx = x + (k == 0) - (k == 1), cy = y + (k == 2) - (k == 3);
          if (is_in(cx, cy) && !island(cx, cy)) stand[i] = north[cy * N + cx];
        }
      }
    }
    for (size_t q = 0; q < queue.size(); q++)
      for (int k = 0; k < 4; k++) {
        const int x = queue[q] % N + (k == 0) - (k == 1), y = queue[q] / N + (k == 2) - (k == 3);
        if (island(x, y) && !host[y * N + x]) host[y * N + x] = 1, stand[y * N + x] = stand[queue[q]], queue.push_back(y * N + x);
      }
  }
  // A platform with cut corners. Its sides are straight although its cells form little steps.
  struct Octagon { int x0, x1, y0, y1, a, b, c, d; };
  std::vector<Octagon> octagons;
  std::vector<int> octagon_of(N * N, -1);
  {
    std::vector<uint8_t> seen(N * N, 0);
    for (int i = 0; i < N * N; i++) {
      if (!host[i] || seen[i]) continue;
      std::vector<int> all(1, i);
      seen[i] = 1;
      Octagon o = { N, 0, N, 0, 2 * N, 0, N, -N };
      for (size_t q = 0; q < all.size(); q++) {
        const int x = all[q] % N, y = all[q] / N;
        o.x0 = std::min(o.x0, x), o.x1 = std::max(o.x1, x + 1), o.y0 = std::min(o.y0, y), o.y1 = std::max(o.y1, y + 1);
        o.a = std::min(o.a, x + y), o.b = std::max(o.b, x + y + 2), o.c = std::min(o.c, x - y - 1), o.d = std::max(o.d, x + 1 - y);
        for (int k = 0; k < 4; k++) {
          const int cx = x + (k == 0) - (k == 1), cy = y + (k == 2) - (k == 3);
          if (in(cx, cy) && host[cy * N + cx] && !seen[cy * N + cx]) seen[cy * N + cx] = 1, all.push_back(cy * N + cx);
        }
      }
      int cells = 0;
      for (int y = o.y0; y < o.y1; y++)
        for (int x = o.x0; x < o.x1; x++) cells += x + y >= o.a && x + y + 2 <= o.b && x - y - 1 >= o.c && x + 1 - y <= o.d;
      if (cells != (int)all.size() || o.a - o.x0 - o.y0 < 3 || o.x1 + o.y1 - o.b < 3 || o.c - o.x0 + o.y1 < 3 || o.x1 - o.y0 - o.d < 3 || o.x1 - o.x0 < 10 || o.y1 - o.y0 < 10) continue;
      for (int c : all) octagon_of[c] = (int)octagons.size();
      octagons.push_back(o);
    }
  }
  // All walls of a room have the same height.
  std::vector<int> count(13, 0);
  for (int y = 1; y < N; y++)
    for (int x = 0; x < N; x++) {
      int ledge;
      if (is_in(x, y) && kind(x, y - 1) == RoomPlan::kWall && !Ledge(attr_[cell(x, y - 1)])) {
        const int k = depth(x, y - 1, 0, -1, &ledge);
        if (kind(x, y - 1 - k) == RoomPlan::kOut) count[k - ledge]++;
      }
    }
  int tall = 0;
  for (int k = 1; k < 9; k++)
    if (count[k] > count[tall]) tall = k;
  if (tall == 0) tall = 4;
  // Around a floor that is not sunken a wall with a ledge in the middle is one high wall.
  auto one_wall = [&](int x, int y) { return is_in(x, y) && !flank[y * N + x] && north[y * N + x] > -1 && south[y * N + x] > -1; };
  if (lid_h_ == 0) {  // most of the walls are as high as this
    std::vector<int> high(40, 0);
    for (int i = 0; i < N * N; i++) {
      const int x = i % N, y = i / N;
      if (!is_in(x, y) || !is_wall(x, y - 1) || Ledge(attr_[cell(x, y - 1)])) continue;
      int ledge;
      const int k = depth(x, y - 1, 0, -1, &ledge);
      if (k > ledge) high[std::min(std::max(k, ledge), ledge + tall)]++;
    }
    lid_h_ = (std::max_element(high.begin(), high.end()) - high.begin()) * kCell;
    if (lid_h_ == 0) lid_h_ = tall * kCell;
  }
  // High walls in the south lean out more, or they would hide too much of the floor.
  const float south_lean = std::max(kLeanOut, 1.15f - 24 / lid_h_);

  const float texture_w = w_ * kCell, texture_h = h_ * kCell;
  auto point = [&](float x, float h, float z, float u, float v, float nx, float ny, float nz) {
    return Vertex{ x0_ + (mx * kCell) + x, h, y0_ + (my * kCell) + z, mx * kCell + u, my * kCell + v, nx, ny, nz, kMatGround, 0, 0, 0, texture_w, texture_h };
  };
  auto clip = [&](Vertex *q, float u0, float v0, float u1, float v1) {
    for (int k = 0; k < 4; k++) q[k].u0 = mx * kCell + u0, q[k].v0 = my * kCell + v0, q[k].u1 = mx * kCell + u1, q[k].v1 = my * kCell + v1;
  };
  // Every doorway is the same hollow in the wall, to all four sides. Its sides and its back are shaded, so that the depth
  // is seen from straight ahead too. at(end, h): the wall at one of both ends of this piece, h above the floor; (dx, dz): into it.
  // A door that is still shut stays flat in its wall: only a way that is open goes into it.
  auto open_door = [&](int x, int y, int dx, int dy) {
    if (kind(x, y) != RoomPlan::kDoor) return false;
    for (int d = 0; d < 4 && in(x + dx * d, y + dy * d); d++)
      if (attr_[cell(x + dx * d, y + dy * d)] >= 0xf0) return false;
    return true;
  };
  // Where doorways and flights of steps are built. The height map also shows the parts of a room that Link is not in,
  // and what is built there has to be there as well.
  const bool all_parts = Hd2dHeightMap() && s.indoors;
  bool every = false;  // first the part that Link is in, then the others
  auto built = [&](int x, int y) { return every ? in(x, y) && area[y * N + x] >= 0 : is_in(x, y); };
  auto steps = [&](int x, int y) { const int a = in(x, y) ? attr_[cell(x, y)] : 0; return (a >= 0x30 && a <= 0x3f) || a == 0x5e || a == 0x5f; };
  // North, west, east, south. Without the height map the wall in the south is only seen from behind and stays whole.
  // A doorway between two parts is seen from both of them, and only one hollow can be pressed there: the first one.
  for (int pass = 0; pass < (all_parts ? 2 : 1); pass++)
  for (int way = 0; way < (all_parts ? 4 : 3); way++) {
    every = pass == 1;
    const int dx = way == 1 ? -1 : way == 2, dy = way == 0 ? -1 : way == 3, ax = dy ? 1 : 0, ay = dx ? 1 : 0;
    auto mouth = [&](int x, int y) {  // the first cell of a doorway, seen from the floor before it
      return in(x, y) && in(x - dx, y - dy) && built(x - dx, y - dy) && !plan.blank[(y - dy) * N + x - dx] && kind(x - dx, y - dy) != RoomPlan::kDoor && (attr_[cell(x, y)] != 0 || steps(x + dx, y + dy)) && open_door(x, y, dx, dy);
    };
    for (int y = 0; y < N; y++)
      for (int x = 0; x < N; x++) {
        if (!mouth(x, y) || mouth(x - ax, y - ay)) continue;
        int n = 1;
        while (mouth(x + ax * n, y + ay * n)) n++;
        if (n < 2 || n > 4) continue;
        // A door has wall on both sides. Without it this is the flank of a door that leads another way.
        auto open_floor = [&](int cx, int cy) { return in(cx, cy) && kind(cx, cy) == RoomPlan::kFloor && attr_[cell(cx, cy)] == 0; };
        if (open_floor(x - ax, y - ay) || open_floor(x + ax * n, y + ay * n)) continue;
        // Before a door there is room to walk up to it, not only the other side of a doorway.
        bool before = true;
        for (int d = 1; d <= 3; d++) before &= in(x - dx * d, y - dy * d) && built(x - dx * d, y - dy * d) && kind(x - dx * d, y - dy * d) != RoomPlan::kWall && kind(x - dx * d, y - dy * d) != RoomPlan::kOut;
        if (!before) continue;
        // A flight of stairs that only ends under a gable is no doorway, its steps are built by themselves.
        const int first = attr_[cell(x, y)];
        if (first >= 0x30 && first <= 0x3f) continue;
        // Nor is a big locked door (shut, so flat like the wall) or the mouth of a pipe.
        if (first == 0x01 || first == 0x02 || (first >= 0xb0 && first <= 0xbf)) continue;
        // Spiral stairs and the like are drawn inside their doorway. Some doorways carry a gable with an arrow.
        const bool stairs = first == 0x5e || first == 0x5f || (first == 0 && steps(x + dx, y + dy));
        const int tile = way == 0 && y >= 2 ? s.words[cell(x, y - 2)] & 0x3ff : 0;
        const float X = (mx + x) * kCell, Y = (my + y) * kCell, L = n * kCell;
        if (tile == 0x1b3) continue;  // behind a waterfall a way stays hidden
      // The frame at the back of the way. One kind of side door has teeth under it, which belong to the dark.
      const int back = dx && y >= 0 ? s.words[cell(x + 2 * dx, y)] & 0x3ff : 0;
      const float lintel = back == 0xb3 ? 20 : 16;
      AddTub(way == 1 ? X + kCell : X, way == 0 ? Y + kCell : Y, L, (float)dx, (float)dy, stairs, tile == 0x9d || tile == 0xb6 || tile == 0xb9, lintel);
      if (pass == 1 || way == 3) {  // (the frames of two doors side by side may touch, their openings never do)
        const Tub &t = tubs_.back();
        bool taken = false;
        for (size_t k = 0; k + 1 < tubs_.size(); k++)
          taken |= t.u0 + 8 < tubs_[k].u1 - 8 && tubs_[k].u0 + 8 < t.u1 - 8 && t.v0 + 4 < tubs_[k].v1 - 4 && tubs_[k].v0 + 4 < t.v1 - 4;
        if (taken) tubs_.pop_back();
      }
      }
  }
  // The straight two-tile stair has three rows on the wall and a fourth painted
  // on the landing. Fold that last row up into the bottom step as well. It is told
  // by its drawing: whether its rails count as steps or as furniture differs from
  // room to room. Water stairs and ladders end in other tiles.
  every = all_parts;
  auto flight = [&](int x, int y) {
    if (x < 1 || x + 2 >= N || y + 3 >= N || !built(x, y)) return false;
    for (int r = 0; r < 4; r++)
      for (int c = 0; c < 2; c++)
        if ((s.words[cell(x + c, y + r)] & 0xc3ff) != 0x004e + r * 16 + c * 0x4000) return false;
    return north[y * N + x] - 24 == south[(y + 2) * N + x];
  };
  auto draw_flight = [&](float x, float y, float top, bool reversed) {
    const float z = y + top, run = reversed ? 56 : 12, drop = 24;
    const size_t first = verts_.size();
    const int dir = reversed ? -1 : 1;
    auto strip = [&](float left, float width, float h, float end, float d, float back, float v, float last) {
      const float len = std::hypot(h - end, d - back);
      auto corner = [&](float u, float height, float depth, float row) {
        return point(x + u, top - height, z + dir * depth, x + u, y + dir * row, 0, (back - d) / len, dir * (end - h) / len);
      };
      Quad(corner(left, h, d, v), corner(left, end, back, last),
           corner(left + width, end, back, last), corner(left + width, h, d, v));
    };
    // Top surface and riser take separate bands of the original stair art.
    const float rows[] = {0, 10, 16, 21, 26, 31};
    for (int n = 0; n < 5; n++) {
      const float h = drop * n / 5, end = drop * (n + 1) / 5;
      const float d = run * n / 5, front = run * (n + 1) / 5, lip = rows[n + 1] - (n ? 2 : 3);
      strip(0, 16, h, h, d, front, reversed ? rows[n] : lip - 3, reversed ? rows[n + 1] : lip);
      strip(0, 16, h, end, front, front, lip, rows[n + 1]);
    }
    for (int side : {-1, 1}) {
      const float left = side < 0 ? -8 : 16;
      strip(left, 8, 0, 0, 0, 3, 0, 4);
      strip(left, 8, 0, drop - 3, 3, run + 1, 4, 29);
      strip(left, 8, drop - 3, drop, run + 1, run + 1, 29, 32);
      for (int face : {-1, 1}) {
        auto edge = [&](float h, float d) {
          return point(x + left + (face > 0 ? 8 : 0), top - h, z + dir * d,
                       x + left + 2 + 4 * d / run, y + dir * (5 + h), face, 0, 0);
        };
        Quad(edge(0, 0), edge(drop, 0), edge(drop, run + 1), edge(drop - 3, run + 1));
        verts_.insert(verts_.end(), {edge(0, 0), edge(drop - 3, run + 1), edge(0, 3)});
      }
    }
    for (size_t i = first; i < verts_.size(); i++) verts_[i].own = kStairsOwn;  // the height map keeps them, they grow with the walls
  };
  // Bridges: where the lower floor goes on below the upper one. There is no slope there but a thin edge, and below it one sees through.
  std::vector<uint8_t> hollow(N * N, 0), cut_slope(N * N, 0);  // cut_slope: beside its edge the slope is lower than the upper floor
  std::vector<float> bottom(N * N, 0);
  std::vector<int> bottom_cell(N * N, 0);  // where in the texture its drawing is
  std::vector<uint8_t> span(N * N, 0);       // all cells of a bridge, its rails and its masonry too
  std::vector<float> span_high(N * N, 0), span_low(N * N, 0);
  std::vector<int> span_cell(N * N, 0);      // where the drawing of the floor below them is
  {
    std::vector<uint8_t> seen(N * N, 0);
    std::unordered_map<int, int> known;
    for (int i = 0; i < N * N; i++) {
      if (seen[i] || !room.under[i]) continue;
      std::vector<int> piece(1, i);
      seen[i] = 1;
      float low = 1, high = -999;
      for (size_t q = 0; q < piece.size(); q++) {
        const int c = piece[q];
        if (inside[c] && !flank[c]) high = std::max(high, south[c]);
        for (int k = 0; k < 4; k++) {
          const int x = c % N + (k == 0) - (k == 1), y = c / N + (k == 2) - (k == 3), j = y * N + x;
          if (!in(x, y)) continue;
          if (room.under[j]) { if (!seen[j]) seen[j] = 1, piece.push_back(j); }
          else if (room.low[j] && inside[j] && !flank[j] && north[j] == south[j]) low = std::min(low, north[j]);
        }
      }
      if (getenv("PLAN")) fprintf(stderr, "bridge at %d,%d: %d cells, floor %g below %g\n", i % N, i / N, (int)piece.size(), low, high);
      if (low > 0 || high < low + 2 * kCell) continue;
      auto spare = [&](int c) {  // a place in the texture for the drawing of the floor below this cell
        auto it = known.find(room.under[c]);
        if (it == known.end()) {
          const int used = (int)known.size() % w_;
          if (!used) spare_.resize(spare_.size() + w_, SpareCell{ 0, 0, SpareCell::kEmpty });
          const int at = (int)spare_.size() - w_ + used;
          spare_[at] = { room.under[c], 0, SpareCell::kWhole };
          it = known.insert({ room.under[c], w_ * h_ + at }).first;
        }
        return it->second;
      };
      for (int c : piece) span[c] = 1, span_high[c] = high, span_low[c] = low, span_cell[c] = spare(c);
      // In the rows where the way goes on over solid ground, the game has tiles below that are never seen. The floor there
      // gets the drawing from two cells further in.
      for (int k = 0; k < 4; k++) {
        const int dx = (k == 0) - (k == 1), dy = (k == 2) - (k == 3);
        auto past = [&](int c) { const int x = c % N + dx, y = c / N + dy; return in(x, y) && !room.under[y * N + x]; };
        bool goes_on = false;
        for (int c : piece) goes_on |= past(c) && inside[c + dy * N + dx] && plan.kind[c] != RoomPlan::kWall && north[c + dy * N + dx] == high;
        if (!goes_on) continue;
        for (int c : piece) {
          const int x = c % N - 2 * dx, y = c / N - 2 * dy;
          if (past(c) && in(x, y) && room.under[y * N + x]) span_cell[c] = spare(y * N + x);
        }
      }
      for (int c : piece) {
        room_under_[cell(c % N, c / N)] = low;
        if (!inside[c] || (!flank[c] && north[c] < low + 2 * kCell)) continue;
        hollow[c] = 1, bottom[c] = low, bottom_cell[c] = span_cell[c];
      }
    }
    // Where its open side ends, the slope beside it does not turn towards it: the wall there runs on straight until it meets the edge of the bridge.
    for (int i = 0; i < N * N; i++)
      for (int k = 0; k < 4 && hollow[i] && flank[i]; k++) {
        const int dx = (k == 0) - (k == 1), dy = (k == 2) - (k == 3), x = i % N, y = i / N;
        if (!in(x + dx, y + dy) || hollow[(y + dy) * N + x + dx] || !flank[(y + dy) * N + x + dx]) continue;
        const int v = (y + (dy > 0)) * (N + 1) + x + (dx > 0), w = v + (dx ? N + 1 : 1), on = dy * (N + 1) + dx;
        const float low = bottom[i];
        const int outer = flank_height[v] < flank_height[w] ? v : w, inner = outer == v ? w : v;
        if (flank_height[outer] > low + 0.5f || flank_height[inner] < low + 0.5f) continue;
        const float step = flank_height[outer + on] - low;  // how fast that wall rises
        if (step < 1) continue;
        flank_height[inner] = low, cut_slope[(y + dy) * N + x + dx] = 1;
        for (int d = 1, cx = x + dx, cy = y + dy; d < 7 && in(cx, cy) && flank[cy * N + cx]; d++, cx += dx, cy += dy) {
          cut_slope[cy * N + cx] = 1;
          if (flank_height[inner + on * d] <= low + step * d) break;
          flank_height[inner + on * d] = low + step * d;
        }
      }
  }
  // At narrow places the drawing only has something dark between two levels.
  auto is_dark = [&](int c) {
    const int word = s.words[cell(c % N, c / N)];
    int sum = 0;
    for (int k = 0; k < 64; k++) {
      const int at = s.bg_tile_addr + (word & 0x3ff) * 16 + (k >> 3), lo = s.vram[at & 0x7fff] >> (k & 7), hi = s.vram[(at + 8) & 0x7fff] >> (k & 7), p = (lo & 1) | (lo >> 8 & 1) << 1 | (hi & 1) << 2 | (hi >> 8 & 1) << 3;
      const int c15 = s.full_colours[p ? (word >> 10 & 7) * 16 + p : 0];
      sum += (c15 & 31) + (c15 >> 5 & 31) + (c15 >> 10 & 31);
    }
    return sum < 64 * 14;
  };
  row_start_[0] = { 0, 0 };
  row_start_[1].assign(my, 0), row_start_[2].clear();

  // A diagonal wall leans at each end like the wall it meets there, in between it turns from one to the other.
  // at the left and at the right edge of a cell, for each step up. Its drawing runs across the diagonal:
  // for each step up it goes on by <across> to the side and half a step up. slide: taken from further along.
  // joint: where it meets a wall that runs from west to east.
  struct Lean { float x[2], z[2], across, rise, slide, joint; };
  auto diagonal = [&](int x, int y) { return kind(x, y) == RoomPlan::kSlope || (in(x, y) && bevel[y * N + x]); };
  auto turning = [&](int x, int y) {
    const bool left = is_wall(x - 1, y), up = is_wall(x, y - 1);
    const int wx = left ? -1 : 1, vy = up ? -1 : 1, rise = left == up ? -1 : 1;  // rise: the way of the edge from left to right
    auto same = [&](int cx, int cy) { return is_in(cx, cy) && diagonal(cx, cy) && is_wall(cx + wx, cy) && is_wall(cx, cy + vy); };
    int a = 0, b = 0;
    while (a < N && same(x - a - 1, y - (a + 1) * rise)) a++;
    while (b < N && same(x + b + 1, y + (b + 1) * rise)) b++;
    auto side = [&](int ex, int ey, int dx) {
      const int dy = dx * rise;
      return (is_in(ex, ey + dy) && is_wall(ex + wx, ey + dy)) || (is_in(ex + dx, ey + dy) && is_wall(ex + dx + wx, ey + dy));
    };
    const float l = side(x - a, y - a * rise, -1), r = side(x + b, y + b * rise, 1), n = (float)(a + b + 1);
    Lean out;
    for (int k = 0; k < 2; k++) {
      const float s = l + (r - l) * (a + k) / n;
      out.x[k] = s * wx * kLeanOut, out.z[k] = up ? 0 : (1 - s) * south_lean;
    }
    out.across = wx * 0.5f, out.rise = rise, out.slide = 0, out.joint = (r < l ? x + b + 1 : x - a) * kCell;
    if (a + b >= 4) {  // where it bends into the room the drawing of the other wall begins early
      if (a < 2 && l != (wx < 0)) out.slide = 2 * kCell;
      else if (b < 2 && r != (wx > 0)) out.slide = -2 * kCell;
    }
    return out;
  };
  // The drawing of a diagonal wall is turned by 45 degrees, its pixels would stand on their tips. It gets the
  // stones of the nearest straight wall as high as it: six cells of a pattern that repeats after four.
  auto plain = [&](int x, int y) { return kind(x, y) == RoomPlan::kWall && attr_[cell(x, y)] != 0x54; };  // no door, no hatch
  // Where there is no such wall four cells do, if their pattern repeats after two.
  int run = 6;  // how many cells the last one found has
  auto stones = [&](int x, int y, int high) {
    int best = -1, near = 1 << 20;
    for (run = 6; run >= 4 && best < 0; run -= 2)
    for (int cy = high + 1; cy < N; cy++)
      for (int cx = 0; cx + run <= N; cx += run - 2) {
        const int d = std::abs(cx + 3 - x) + std::abs(cy - y);
        if (d >= near) continue;
        bool same = true;
        for (int k = 0; k < run && same; k++) {
          same = is_in(cx + k, cy) && !diagonal(cx + k, cy) && !is_wall(cx + k, cy - high - 1);
          for (int h = 1; h <= high && same; h++)
            same = is_wall(cx + k, cy - h) && plain(cx + k, cy - h) && !Ledge(attr_[cell(cx + k, cy - 1)]) && (k < run - 2 || s.words[cell(cx + k, cy - h)] == s.words[cell(cx + k - run + 2, cy - h)]);
        }
        if (same) best = cy * N + cx, near = d;
      }
    run = best < 0 ? 6 : run + 2;
    return best;
  };
  auto along = [&](const Lean &turn, float X) {  // how far into these stones a cell at X begins
    const float d = turn.joint + (X - turn.joint) * 1.41421f, period = (run - 2) * kCell;
    return d - std::floor(d / period) * period;
  };
  // Below things the floor goes on with the pattern beside them, which repeats every 4 x 2 cells.
  auto bare = [&](int x, int y) { return is_in(x, y) && kind(x, y) == RoomPlan::kFloor && attr_[cell(x, y)] == 0; };
  auto floor_cell = [&](int x, int y) {
    if (kind(x, y) != RoomPlan::kThing) return cell(x, y);
    // A knight of stone stands higher than the box of a thing did: below him lies what lies before him.
    for (int k = 0; k < 6; k++) {
      const int up = k / 2;
      auto tile = [&](int cx, int cy) { return in(cx, cy) ? s.words[cell(cx, cy)] & 0x43ff : -1; };
      const int left = x - k % 2;
      if (tile(left, y - up) != 0x100 || tile(left + 1, y - up) != 0x4100 || tile(left, y - up + 2) != 0x112) continue;
      const int below = y - up + 3;
      if (in(x, below) && bare(x, below)) return cell(x, below);
    }
    int best = -1, near = 1 << 20;
    // What lies on at least two sides of it goes on below it, so that no carpet or tiles reach under it.
    int found[4], num = 0, goes_on = -1;  // goes_on: there it does not change to something else on the way
    bool beside = false;
    for (int k = 0; k < 4; k++) {
      const int dx = k == 0 ? 4 : k == 1 ? -4 : 0, dy = k == 2 ? 2 : k == 3 ? -2 : 0;
      int cx = x + dx, cy = y + dy;
      while (in(cx, cy) && kind(cx, cy) == RoomPlan::kThing) cx += dx, cy += dy;
      if (in(cx, cy) && bare(cx, cy) && area[cy * N + cx] == area[y * N + x]) {
        int ax = x, ay = y;  // the first cell beside the thing
        while (in(ax, ay) && kind(ax, ay) == RoomPlan::kThing) ax += (dx > 0) - (dx < 0), ay += (dy > 0) - (dy < 0);
        if (goes_on < 0 && in(ax + dx, ay + dy) && s.words[cell(ax, ay)] == s.words[cell(ax + dx, ay + dy)]) goes_on = cell(cx, cy);
        found[num++] = cell(cx, cy), beside |= k < 2;
      }
    }
    for (int k = 0; k < num; k++)
      for (int j = k + 1; j < num; j++)
        if (s.words[found[k]] == s.words[found[j]]) return found[k];
    if (goes_on >= 0) return goes_on;
    if (beside) return found[0];
    for (int cy = (y & 1); cy < N; cy += 2)
      for (int cx = (x & 3); cx < N; cx += 4) {
        const int d = std::abs(cx - x) + std::abs(cy - y);
        if (d < near && bare(cx, cy) && area[cy * N + cx] == area[y * N + x]) best = cell(cx, cy), near = d;
      }
    return best >= 0 ? best : cell(x, y);
  };
  // At corners the drawing of the wall above can hide that of the slope, and things hide it too. Such a cell
  // looks like the nearest one that lies in the same way at a floor.
  std::vector<int> slope_like(N * N, -1), brink_like(N * N, -1);
  {
    std::vector<int> key(N * N, 0);
    std::unordered_map<int, int> as_slope, as_wall;
    auto word = [&](int c) { return s.words[cell(c % N, c / N)]; };
    for (int i = 0; i < N * N; i++) {
      if (!flank[i]) continue;
      const int x = i % N, y = i / N;
      int best = 1 << 20;
      for (int dy = -5; dy <= 5; dy++)
        for (int dx = -5; dx <= 5; dx++) {
          const int d = dx * dx + dy * dy;
          if (is_in(x + dx, y + dy) && !flank[(y + dy) * N + x + dx] && kind(x + dx, y + dy) != RoomPlan::kThing && kind(x + dx, y + dy) != RoomPlan::kSteps && north[(y + dy) * N + x + dx] < -4 && d < best) best = d, key[i] = (dy + 8) * 16 + dx + 8;
        }
      if (best == 1 << 20) key[i] = 0;
      else if (!niche[i]) as_slope[word(i)]++;
    }
    for (int i = 0; i < N * N; i++)  // the wall right behind the slope and farther out
      for (int k = 0; k < 4 && flank[i]; k++) {
        const int dx = (k == 0) - (k == 1), dy = (k == 2) - (k == 3);
        for (int d = 1; d <= tall && is_wall(i % N + dx * d, i / N + dy * d); d++) as_wall[word(i + d * (dy * N + dx))]++;
      }
    for (int i = 0; i < N * N; i++) {  // where one jumps down the drawing can have a hole
      const int x = i % N, y = i / N;
      if (!is_in(x, y) || flank[i] || room.low[i] || plan.kind[i] != RoomPlan::kFloor || !Ledge(attr_[cell(x, y)])) continue;
      bool hole = false;
      for (int k = 0; k < 4; k++) {
        const int cx = x + (k == 0) - (k == 1), cy = y + (k == 2) - (k == 3);
        hole |= in(cx, cy) && room.low[cy * N + cx];
      }
      int near = 1 << 20;
      for (int c = 0; c < N * N && hole; c++) {
        if (!is_in(c % N, c / N) || room.low[c] || attr_[cell(c % N, c / N)] != 0 || (c ^ i) & 3 || (c / N ^ y) & 3) continue;
        const int d = std::abs(c % N - x) + std::abs(c / N - y);
        if (d < near) near = d, brink_like[i] = c;
      }
    }
    auto strange = [&](int c) { return niche[c] || as_wall[word(c)] > as_slope[word(c)]; };
    for (int i = 0; i < N * N; i++) {
      if (!key[i] || kind(i % N, i / N) == RoomPlan::kDoor || !strange(i)) continue;
      int near = 1 << 20;
      for (int c = 0; c < N * N; c++) {
        if (c == i || key[c] != key[i] || strange(c) || !plain(c % N, c / N) || Thing(attr_[cell(c % N, c / N)])) continue;
        const int d = std::abs(c % N - i % N) + std::abs(c / N - i / N) + ((c ^ i) & 1 ? 300 : (c ^ i) & 2 ? 100 : 0) + ((c / N ^ i / N) & 1 ? 300 : 0);
        if (d < near) near = d, slope_like[i] = c;
      }
    }
  }
  // The walls around the room are one closed ring of the same height: it stands on the outline of the floor and
  // of the slopes, and its upper edge is the same line moved outwards. Neighbouring pieces share their corners.
  enum { kNorthEdge = 1, kSouthEdge = 2, kWestEdge = 4, kEastEdge = 8, kSlant = 16 };
  std::vector<uint8_t> ring_edges(N * N, 0), no_edge(N * N, 0);
  std::vector<std::vector<Vertex>> ring_rows(N + 1);
  {
    const float H = lid_h_;
    auto recess = [&](int x, int y) { return in(x, y) && niche[y * N + x] && !flank[y * N + x]; };
    auto leads_out = [&](int x, int y, int dx, int dy) {  // is there a wall that ends at the outside?
      int cx = x + dx, cy = y + dy;
      if (recess(cx, cy)) cx += dx, cy += dy;
      if (is_in(cx, cy) || !is_wall(cx, cy)) return false;
      for (int d = 1; d < 12; d++, cx += dx, cy += dy) {
        if (!in(cx, cy) || (plan.kind[cy * N + cx] == RoomPlan::kOut)) return true;
        if (island(cx, cy)) return false;
        if (plan.area[cy * N + cx] >= 0 && !is_in(cx, cy)) return true;
        if (is_in(cx, cy)) return (area[cy * N + cx] >= 0 && area[y * N + x] >= 0 && plan.group[area[cy * N + cx]] != plan.group[area[y * N + x]]) || d - 1 >= 2 * tall;
      }
      return true;
    };
    auto slanted = [&](int x, int y) { return diagonal(x, y) && is_wall(x - 1, y) != is_wall(x + 1, y) && is_wall(x, y - 1) != is_wall(x, y + 1); };
    for (int i = 0; i < N * N; i++) {
      const int x = i % N, y = i / N;
      if (!is_in(x, y) || island(x, y) || recess(x, y)) continue;
      if (slanted(x, y)) {
        if (leads_out(x, y, is_wall(x - 1, y) ? -1 : 1, 0) && leads_out(x, y, 0, is_wall(x, y - 1) ? -1 : 1)) ring_edges[i] = kSlant;
        continue;
      }
      ring_edges[i] = leads_out(x, y, 0, -1) * kNorthEdge | leads_out(x, y, 0, 1) * kSouthEdge | leads_out(x, y, -1, 0) * kWestEdge | leads_out(x, y, 1, 0) * kEastEdge;
    }
    // An abyss can reach the edge of the picture. The end of a wall beside it is no wall of its own.
    for (int y = 0; y < N; y++)
      for (int side = 0; side < 2; side++)
        for (int bit = kNorthEdge; bit <= kSouthEdge; bit++) {
          int n = 0;
          auto here = [&](int k) { return y * N + (side ? N - 1 - k : k); };
          while (n < N && (ring_edges[here(n)] & bit) && attr_[cell(here(n) % N, y)] == 0x20) n++;
          if (n <= tall + 2) for (int k = 0; k < n; k++) ring_edges[here(k)] &= ~bit, no_edge[here(k)] |= bit;
        }
    std::vector<float> ox((N + 1) * (N + 1), 0), oz(ox);
    std::vector<uint8_t> fixed(ox.size(), 0);
    for (int i = 0; i < N * N; i++) {
      const int v = i / N * (N + 1) + i % N, e = ring_edges[i];
      if (e & kNorthEdge) fixed[v] = fixed[v + 1] = 1;
      if (e & kSouthEdge) fixed[v + N + 1] = fixed[v + N + 2] = 1, oz[v + N + 1] = oz[v + N + 2] = south_lean * H;
      if (e & kWestEdge) fixed[v] = fixed[v + N + 1] = 1, ox[v] = ox[v + N + 1] = -kLeanOut * H;
      if (e & kEastEdge) fixed[v + 1] = fixed[v + N + 2] = 1, ox[v + 1] = ox[v + N + 2] = kLeanOut * H;
    }
    struct Way { int dx, dy, bit; };
    const Way ways[4] = { { 0, -1, kNorthEdge }, { 0, 1, kSouthEdge }, { -1, 0, kWestEdge }, { 1, 0, kEastEdge } };
    // Columns with curtains between them in a wall at the side: their foot is drawn on the floor, the rest is three cells high.
    auto curtains = [&](int x, int y, const Way &w) {
      if (!w.dx || !in(x + w.dx * 3, y)) return false;
      const int t0 = s.words[cell(x, y)] & 0x3ff, t1 = s.words[cell(x + w.dx * 3, y)] & 0x3ff;
      return (t0 == 0x171 && t1 == 0x151) || (t0 == 0x156 && t1 == 0x17e);
    };
    // How the drawing of this piece can be used. 2: a plain wall, 1: something else that belongs here, 0: the stones of another wall or too few.
    auto drawing = [&](int x, int y, const Way &w) {
      const int sx = w.dy ? 1 : 0, sy = 1 - sx;
      int k = 0;
      if (curtains(x, y, w)) return 1;
      for (int d = 1; d <= tall && in(x + w.dx * d, y + w.dy * d); d++)
        if (plan.hung[(y + w.dy * d) * N + x + w.dx * d]) return 1;
      if (recess(x + w.dx, y + w.dy)) return 0;
      while (k < 12 && is_wall(x + w.dx * (k + 1), y + w.dy * (k + 1))) k++;
      bool simple = true, door = false, pillar = false;
      for (int d = 1; d <= tall; d++) {
        simple &= plain(x + w.dx * d, y + w.dy * d);
        door |= kind(x + w.dx * d, y + w.dy * d) == RoomPlan::kDoor;
        pillar |= w.dy < 0 && in(x, y - d) && attr_[cell(x, y - d)] == 2;
      }
      if (door || kind(x + w.dx, y + w.dy) == RoomPlan::kDoor) return 1;
      if (w.dy < 0 && y > 0) if (const int t = s.words[cell(x, y - 1)] & 0x3ff; t == 0x1a0 || t == 0x1b2) return 1;  // a face that spits water
      for (int s2 = -1; s2 <= 1; s2 += 2)
        for (int t = 1; t <= tall; t++) {
          const int cx = x + sx * s2 * t, cy = y + sy * s2 * t;
          if (is_in(cx, cy) && is_in(cx + w.dx, cy + w.dy) && !recess(cx + w.dx, cy + w.dy)) return pillar && diagonal(cx + w.dx, cy + w.dy) ? 1 : 0;  // a corner that points into the room
          if (!is_in(cx, cy) || !(ring_edges[cy * N + cx] & w.bit)) break;
        }
      if (k < tall) return 0;
      return k == tall && simple ? 2 : 1;
    };
    // Pillars in the wall are drawn a little lower than the wall: how high the drawing is, in pixels.
    auto colour = [&](int word, int px, int py) {
      const int row = word & 0x8000 ? 7 - py : py, k = word & 0x4000 ? px : 7 - px, at = s.bg_tile_addr + (word & 0x3ff) * 16 + row;
      const int lo = s.vram[at & 0x7fff] >> k, hi = s.vram[(at + 8) & 0x7fff] >> k, c = (lo & 1) | (lo >> 8 & 1) << 1 | (hi & 1) << 2 | (hi >> 8 & 1) << 3;
      return (int)s.full_colours[c ? (word >> 10 & 7) * 16 + c : 0];
    };
    std::vector<int> beyond;  // the colours of the pattern outside
    for (int k = 0; k < 8 * 64; k++) beyond.push_back(colour(s.words[cell(plan.out_x + (k >> 6 & 3), plan.out_y + (k >> 8))], k & 7, k >> 3 & 7));
    std::sort(beyond.begin(), beyond.end()), beyond.erase(std::unique(beyond.begin(), beyond.end()), beyond.end());
    auto drawn_to = [&](int x, int y, const Way &w, int o) {  // how many pixels of the wall are drawn in this line across it
        int k = 0;
        while (k < tall + 1 && is_wall(x + w.dx * (k + 1), y + w.dy * (k + 1))) k++;
        int d = k * 8;
        for (; d > 0; d--) {
          const int cx = x + w.dx * ((d - 1) / 8 + 1), cy = y + w.dy * ((d - 1) / 8 + 1), t = (d - 1) & 7;
          if (!in(cx, cy)) continue;
          const int px = w.dx > 0 ? t : w.dx < 0 ? 7 - t : o, py = w.dy > 0 ? t : w.dy < 0 ? 7 - t : o;
          if (!std::binary_search(beyond.begin(), beyond.end(), colour(s.words[cell(cx, cy)], px, py))) break;
        }
        return d;
    };
    auto drawn = [&](int x, int y, const Way &w, float *high) {
      if (curtains(x, y, w)) return std::fill(high, high + 8, 24 / H), true;
      bool even = true;
      for (int o = 0; o < 8; o++) {
        const int d = drawn_to(x, y, w, o);
        high[o] = d >= tall * 3 && d < tall * 8 + 8 ? d / (tall * kCell) : 1.0f;
        even &= high[o] == 1;
      }
      return !even;
    };
    std::vector<int> pure[4];
    for (int w = 0; w < 4; w++)
      for (int i = 0; i < N * N; i++)
        if ((ring_edges[i] & ways[w].bit) && drawing(i % N, i / N, ways[w]) == 2) pure[w].push_back(i);
    auto emit = [&](int row, bool behind, float xa, float za, float ha, float xb, float zb, float hb, const float *oa, const float *ob, float nx, float ny, float nz, const std::function<void(int, float, float *, float *)> &paint) {
      // a, b: the two ends of the lower edge and their heights
      std::vector<Vertex> &out = ring_rows[std::min(std::max(row, 0), N)];
      auto at = [&](int end, float h) {
        const float f = std::max(h, 0.0f) / H, *o = end ? ob : oa;
        float u, v;
        paint(end, std::max(h, 0.0f), &u, &v);
        Vertex p = point((end ? xb : xa) + o[0] * f, h, (end ? zb : za) + o[1] * f + std::min(h, 0.0f), u, v, nx, ny, nz);
        p.material = behind ? kMatSouth : kMatGround;
        return p;
      };
      auto quad = [&](const Vertex &a, const Vertex &b, const Vertex &c, const Vertex &d) { out.insert(out.end(), { a, b, c, a, c, d }); };
      if (std::min(ha, hb) < -0.5f) quad(at(0, std::max(ha, 0.0f)), at(0, ha), at(1, hb), at(1, std::max(hb, 0.0f)));
      quad(at(0, H), at(0, std::max(ha, 0.0f)), at(1, std::max(hb, 0.0f)), at(1, H));
    };
    // A pillar is drawn as the wall itself, only some pixels further into the room, with its corners cut off. It stands
    // out by as much, two pixels lower than the wall. Behind it the wall goes on.
    std::vector<uint8_t> pillared(N * N, 0);
    for (int w = 0; w < 4; w++) {
      if (w == 1 || !tall || plan.open_sky) continue;  // the wall in the south is seen from behind
      const Way &way = ways[w];
      const int sx = way.dy ? 1 : 0, sy = 1 - sx;
      for (int i = 0; i < N * N; i++) {
        const int x = i % N, y = i / N;
        auto edge = [&](int k) { return in(x + sx * k, y + sy * k) && (ring_edges[(y + sy * k) * N + x + sx * k] & way.bit); };
        if (!edge(0) || edge(-1)) continue;
        std::vector<int> in_by;  // for every line along this piece of the wall
        for (int k = 0; edge(k); k++)
          for (int o = 0; o < 8; o++) in_by.push_back(tall * 8 - drawn_to(x + sx * k, y + sy * k, way, o));
        for (int a = 0, b; a < (int)in_by.size(); a = std::max(b, a + 1)) {
          for (b = a; b < (int)in_by.size() && in_by[b] > 2; b++) {}
          if (b == a) continue;
          const int most = *std::max_element(in_by.begin() + a, in_by.begin() + b);
          int flat = 0;
          for (int k = a; k < b; k++) flat += in_by[k] == most;
          if (b - a < 10 || b - a > 16 || most < 5 || most > 7 || flat * 2 < b - a || flat == b - a) continue;
          const float D = most - 2.0f, T = H - 2, side = w == 3 ? 1 : -1, x0 = x * kCell + (w == 3) * kCell, y0 = y * kCell;
          int c0 = 0, c1 = 0;
          while (in_by[a + c0] < most) c0++;
          while (in_by[b - 1 - c1] < most) c1++;
          for (int k = a / 8; k <= (b - 1) / 8; k++) pillared[(y + sy * k) * N + x + sx * k] |= way.bit;
          std::vector<Vertex> &out = ring_rows[w ? y + (a + b) / 2 / 8 : y];
          auto at = [&](float t, float deep, float h, float line, float from, float nt, float nd, float ny) {  // t: along the wall, line, from: in the drawing
            if (!w) return point(x0 + t, h, y0 + deep, x0 + line, y0 + from - h, nt, ny, nd);
            return point(x0 + side * (kLeanOut * h - deep), h, y0 + t, x0 + side * (h - from), y0 + line, -side * nd, ny, nt);
          };
          auto quad = [&](const Vertex &p, const Vertex &q, const Vertex &r, const Vertex &t) {
            for (Vertex c : { p, q, r, p, r, t }) c.material = kMatGround, out.push_back(c);
          };
          struct Turn { float t, deep; };
          const Turn turn[6] = { { (float)a, 0 }, { (float)a, in_by[a] - 2.0f }, { (float)a + c0, D }, { (float)b - c1, D }, { (float)b, in_by[b - 1] - 2.0f }, { (float)b, 0 } };
          for (int k = 0; k < 5; k++) {
            const Turn &p = turn[k], &q = turn[k + 1];
            const float len = std::max(std::hypot(q.t - p.t, q.deep - p.deep), 0.01f), nt = (p.deep - q.deep) / len, nd = (q.t - p.t) / len;
            // The courses of its stones run around it, as they are drawn in the middle of its front.
            const float lp = k == 2 ? p.t : (a + b) / 2 + 0.5f, lq = k == 2 ? q.t : lp;
            quad(at(p.t, p.deep, T, lp, D, nt, nd, 0), at(p.t, p.deep, 0, lp, D, nt, nd, 0), at(q.t, q.deep, 0, lq, D, nt, nd, 0), at(q.t, q.deep, T, lq, D, nt, nd, 0));
            if (q.t > p.t) quad(at(p.t, 0, T, p.t, 0, 0, 0, 1), at(p.t, p.deep, T, p.t, p.deep, 0, 0, 1), at(q.t, q.deep, T, q.t, q.deep, 0, 0, 1), at(q.t, 0, T, q.t, 0, 0, 0, 1));
          }
        }
      }
    }
    for (int i = 0; i < N * N; i++) {
      const int x = i % N, y = i / N, v = y * (N + 1) + x;
      if (!ring_edges[i] || (plan.open_sky && y < 57)) continue;
      auto base = [&](int right, int lower) { return flank[i] ? flank_height[v + right + lower * (N + 1)] : lower ? south[i] : north[i]; };
      const float X = x * kCell, Y = y * kCell;
      if (ring_edges[i] == kSlant) {
        const bool left = is_wall(x - 1, y), up = is_wall(x, y - 1);
        const int la = left == up, lb = 1 - la;
        const Lean turn = turning(x, y);
        const int va = v + la * (N + 1), vb = v + 1 + lb * (N + 1);
        const float oa[2] = { fixed[va] ? ox[va] : turn.x[0] * H, fixed[va] ? oz[va] : turn.z[0] * H }, ob[2] = { fixed[vb] ? ox[vb] : turn.x[1] * H, fixed[vb] ? oz[vb] : turn.z[1] * H };
        const int from = stones(x, y, tall);
        // Only a few cells of these stones are there. A piece that would reach beyond them is moved.
        float u0 = along(turn, X);
        const float least = std::min(0.0f, oa[0] * 0.7071f), most = std::max(kCell * 1.41421f + ob[0] * 0.7071f, kCell * 1.41421f);
        if (u0 + least < 0 && u0 + most + (run - 2) * kCell <= run * kCell) u0 += (run - 2) * kCell;
        u0 = std::max(std::min(u0, run * kCell - most), -least);
        emit(up ? y : y + tall, !up, X, Y + la * kCell, base(0, la), X + kCell, Y + lb * kCell, base(1, lb), oa, ob, left ? 0.7f : -0.7f, up ? 0 : 0.37f, 0.7f, [&](int end, float h, float *u, float *w) {
          const float *o = end ? ob : oa;
          if (from >= 0) *u = from % N * kCell + u0 + end * kCell * 1.41421f + o[0] * h / H * 0.7071f, *w = from / N * kCell - h;
          else {
            const float slide = o[0] * h / H / 2;
            *u = X + end * kCell + turn.slide + turn.across * h + slide, *w = Y + (end ? lb : la) * kCell + (turn.slide + slide) * turn.rise + (up ? -h / 2 : h / 2);
          }
        });
        continue;
      }
      for (int w = 0; w < 4; w++) {
        if (!(ring_edges[i] & ways[w].bit)) continue;
        const Way &way = ways[w];
        int tx = x, ty = y;
        const int own = (pillared[i] & ways[w].bit) ? 0 : drawing(x, y, ways[w]);
        float high[8] = { 1, 1, 1, 1, 1, 1, 1, 1 };
        const int parts = own == 1 && drawn(x, y, ways[w], high) ? 8 : 1;
        if (!own) {
          int near = 1 << 20;
          for (int c : pure[w]) {
            if (pillared[c] & ways[w].bit) continue;
            const int cx = c % N, cy = c / N, off = w < 2 ? (cx ^ x) & 3 : (cy ^ y) & 3, d = std::abs(cx - x) + std::abs(cy - y) + (off & 1 ? 400 : off ? 200 : 0);
            if (d < near) near = d, tx = cx, ty = cy;
          }
        }
        const int low = w == 1, right = w == 3, va = v + (w < 2 ? low * (N + 1) : right), vb = va + (w < 2 ? 1 : N + 1);
        const float side = right ? 1 : -1, ha = base(right, low), hb = w < 2 ? base(1, low) : base(right, 1);
        for (int part = 0; part < parts; part++) {
          const float f0 = part / (float)parts, f1 = (part + 1) / (float)parts, scale = high[part];
          auto mix = [&](float a, float b, float f) { return a + (b - a) * f; };
          const float oa[2] = { mix(ox[va], ox[vb], f0), mix(oz[va], oz[vb], f0) }, ob[2] = { mix(ox[va], ox[vb], f1), mix(oz[va], oz[vb], f1) };
          if (w < 2) {
            emit(w ? y + tall : y, w, X + f0 * kCell, Y + low * kCell, mix(ha, hb, f0), X + f1 * kCell, Y + low * kCell, mix(ha, hb, f1), oa, ob, 0, w ? 0.37f : 0, w ? 0.93f : 1, [&](int end, float h, float *u, float *t) {
              *u = (tx + (end ? f1 : f0)) * kCell + (end ? ob : oa)[0] * h / H, *t = (ty + low) * kCell + (w ? h : -h) * scale;
            });
          } else {
            emit(y, false, X + right * kCell, Y + f0 * kCell, mix(ha, hb, f0), X + right * kCell, Y + f1 * kCell, mix(ha, hb, f1), oa, ob, -side * 0.93f, 0.37f, 0, [&](int end, float h, float *u, float *t) {
              *u = (tx + right) * kCell + side * h * scale, *t = (ty + (end ? f1 : f0)) * kCell + (end ? ob : oa)[1] * h / H;
            });
          }
        }
      }
    }
  }
  // The border in the south and at the corners: how far away the floor is.
  std::vector<int> border(N * N, 0), base(N * N, 0), corner(N * N, 0), tilt(N * N, 0), full(N * N, 0), ramps(N * N, 0), reach(N * N, 0);
  std::vector<Lean> bend(N * N, Lean{ { 0, 0 }, { south_lean, south_lean }, 0, 0, 0, 0 });
  std::vector<float> foot((N * N) * 2, 0);  // height of the floor at both ends
  // tilt: the floor's edge runs diagonally, corner: column of the floor's edge, negative at the eastern end
  for (int y = 0; y < N; y++)
    for (int x = 0; x < N; x++) {
      if (is_in(x, y) && (ring_edges[y * N + x] & (kSouthEdge | kSlant) || no_edge[y * N + x] & kSouthEdge)) continue;
      if (!is_in(x, y) || !is_wall(x, y + 1) || (Ledge(attr_[cell(x, y + 1)]) && north[y * N + x] == 0 && !flank[y * N + x])) continue;
      int ledge;
      int k = 0;
      while (k < 12 && is_wall(x, y + 1 + k)) k++;
      depth(x, y + 1, 0, 1, &ledge);
      const bool ramp = is_in(x, y + 1 + k) && k <= ledge + 2;  // up to a higher floor
      if (is_in(x, y + 1 + k) && north[(y + 1 + k) * N + x] < south[y * N + x]) continue;  // the wall of the floor there
      const int v = (y + 1) * (N + 1) + x;
      const float feet[2] = { flank[y * N + x] ? flank_height[v] : south[y * N + x], flank[y * N + x] ? flank_height[v + 1] : south[y * N + x] };
      const int last = ramp ? k : std::min(k, ledge + tall);
      const bool slope = diagonal(x, y), left = !slope && is_wall(x - 1, y) && is_wall(x - 1, y + 1), right = !slope && is_wall(x + 1, y) && is_wall(x + 1, y + 1);
      const Lean turn = slope ? turning(x, y) : bend[0];
      for (int d = 1; d <= last; d++)
        for (int cx = x - (left ? last : 0); cx <= x + (right ? last : 0); cx++) {
          const int old = border[(y + d) * N + cx];
          if (!is_wall(cx, y + d) || (old && (old < d || cx != x))) continue;
          tilt[(y + d) * N + cx] = cx != x || !diagonal(x, y) ? 0 : is_wall(x - 1, y) ? 1 : is_wall(x + 1, y) ? -1 : 0;
          foot[((y + d) * N + cx) * 2] = feet[0], foot[((y + d) * N + cx) * 2 + 1] = feet[1];
          bend[(y + d) * N + cx] = turn;
          border[(y + d) * N + cx] = d, base[(y + d) * N + cx] = ledge, full[(y + d) * N + cx] = ramp ? k : one_wall(x, y) ? 0 : ledge, ramps[(y + d) * N + cx] = ramp, reach[(y + d) * N + cx] = last;
          corner[(y + d) * N + cx] = ramp ? 0 : cx < x ? x : cx > x ? -(x + 1) : 0;
        }
    }
  // Wall with floor in the north and in the south of it: the front between two levels.
  std::vector<uint8_t> front(N * N, 0);
  for (int x = 0; x < N; x++)
    for (int y = 1; y < N; y++) {
      if (!is_wall(x, y) || !is_in(x, y - 1)) continue;
      int e = y;
      while (e < N && is_wall(x, e)) e++;
      if (e < N && e - y <= 8 && is_in(x, e) && south[(y - 1) * N + x] != north[e * N + x])
        for (int k = y; k < e; k++) front[k * N + x] = 1;
    }
  auto border_height = [&](float d, int i, int end = 0) {
    if (full[i] && d <= full[i]) return foot[i * 2 + end] * (1 - d / full[i]);
    return (full[i] ? 0 : foot[i * 2 + end]) + kCell * (d - full[i]);
  };
  // Is this the first cell of a way that leaves the room to the south, with a corner of the wall at its side?
  auto outer = [&](int x, int y, int side) {
    auto level = [&](int cx, int cy) { const int v = (cy + 1) * (N + 1) + cx; return flank[cy * N + cx] ? flank_height[v] == 0 && flank_height[v + 1] == 0 : south[cy * N + cx] == 0; };
    if (!is_in(x, y - 1) || (flank[(y - 1) * N + x] && flank_height[y * (N + 1) + x + (side > 0)] != 0)) return false;
    for (int k = 0; k < 3; k++)
      if (!is_in(x, y + k) || (flank[(y + k) * N + x] ? flank_height[(y + k) * (N + 1) + x + (side > 0)] != 0 || flank_height[(y + k + 1) * (N + 1) + x + (side > 0)] != 0 : north[(y + k) * N + x] != 0) || diagonal(x, y + k) || !is_wall(x + side, y + k) || Ledge(attr_[cell(x + side, y + k)])) return false;
    for (int k = 1; k < 3; k++) {
      const int i = y * N + x + side * k;
      if (!is_in(x + side * k, y - 1) || !level(x + side * k, y - 1) || diagonal(x + side * k, y - 1) || !is_wall(x + side * k, y) || border[i] != 1 || corner[i] || ramps[i] || full[i]) return false;
    }
    return true;
  };
  // Keeps what lies on one side of a plane: ax * x + ah * height + az * z <= c
  auto cut_off = [&](size_t from, float ax, float ah, float az, float c) {
    const std::vector<Vertex> all(verts_.begin() + from, verts_.end());
    verts_.resize(from);
    for (size_t t = 0; t + 2 < all.size(); t += 3) {
      Vertex kept[4];
      int n = 0;
      for (int k = 0; k < 3; k++) {
        const Vertex &a = all[t + k], &b = all[t + (k + 1) % 3];
        const float da = ax * a.x + ah * a.y + az * a.z - c, db = ax * b.x + ah * b.y + az * b.z - c;
        if (da <= 0) kept[n++] = a;
        if ((da < 0 && db > 0) || (da > 0 && db < 0)) {
          const float f = da / (da - db);
          Vertex m = a;
          m.x += (b.x - a.x) * f, m.y += (b.y - a.y) * f, m.z += (b.z - a.z) * f, m.u += (b.u - a.u) * f, m.v += (b.v - a.v) * f;
          kept[n++] = m;
        }
      }
      for (int k = 2; k < n; k++) verts_.push_back(kept[0]), verts_.push_back(kept[k - 1]), verts_.push_back(kept[k]);
    }
  };
  // Away from the floor by d in the drawing: this far away in the room, as the walls lean out.
  auto lean = [&](float d, int i, float out) { return d <= full[i] ? d : full[i] + (d - full[i]) * out; };

  // Where the upper floor hides the wall below it, there only is one dark cell between the levels. It would
  // be stretched over the whole height. The next wall that shows its stones lends them.
  auto floor_at = [&](int cx, int cy) { return is_in(cx, cy) && !flank[cy * N + cx]; };
  auto donor = [&](int x, int y, int dx, int dy) {  // the first of three cells of wall that rise in this direction
    int best = -1, near = 1 << 20;
    for (int pass = 0; pass < 2 && best < 0; pass++)  // without such a wall one of the room's own
    for (int c = 0; c < N * N; c++) {
      const int cx = c % N, cy = c / N, d = std::abs(cx - x) + std::abs(cy - y);
      if (d >= near || (dx ? (cy ^ y) & 1 : (cx ^ x) & 3) || !floor_at(cx - dx, cy - dy) || !in(cx + 2 * dx, cy + 2 * dy) || (!pass && !Ledge(attr_[cell(cx + 2 * dx, cy + 2 * dy)]))) continue;
      bool wall = true;
      for (int s = 0; s < 3; s++)
        for (int o = -1; o <= 1; o++) wall &= kind(cx + s * dx + o * dy, cy + s * dy + o * dx) == RoomPlan::kWall;
      for (int o = -1; o <= 1; o++) wall &= floor_at(cx - dx + o * dy, cy - dy + o * dx);
      if (wall) best = c, near = d;
    }
    return best;
  };
  auto steep = [&](int x, int y, const Vertex *q) {
    if (!flank[y * N + x] || kind(x, y) != RoomPlan::kWall) return false;
    for (int k = 0; k < 4; k++) {
      const int dx = (k == 0) - (k == 1), dy = (k == 2) - (k == 3);
      if (!floor_at(x - dx, y - dy) || !floor_at(x + dx, y + dy)) continue;
      const float lo = dx > 0 ? q[0].y : dx < 0 ? q[3].y : dy > 0 ? q[0].y : q[1].y, hi = dx > 0 ? q[3].y : dx < 0 ? q[0].y : dy > 0 ? q[1].y : q[0].y;
      if (hi - lo < 12) continue;
      const int best = donor(x, y, dx, dy);
      if (best < 0) continue;
      const float X = x * kCell, Y = y * kCell, kRim = 3;
      // t: way from the lower to the upper floor, 0..8
      auto strip = [&](float t0, float h0, float t1, float h1, int from, float u0, float u1) {
        const float len = std::sqrt((h1 - h0) * (h1 - h0) + (t1 - t0) * (t1 - t0)), n = -(h1 - h0) / len, up = (t1 - t0) / len;
        const float cu = (from % N) * kCell, cv = (from / N) * kCell;
        auto at = [&](float t, float h, float s, float o) {  // o: 0 or 8, along the edge
          const float px = dx > 0 ? X + t : dx < 0 ? X + kCell - t : X + o, py = dy > 0 ? Y + t : dy < 0 ? Y + kCell - t : Y + o;
          return point(px, h, py + h, dx > 0 ? cu + s : dx < 0 ? cu + kCell - s : cu + o, dy > 0 ? cv + s : dy < 0 ? cv + kCell - s : cv + o, dx * n, up, dy ? std::fabs(n) : 0);
        };
        Quad(at(t0, h0, u0, 0), at(t0, h0, u0, kCell), at(t1, h1, u1, kCell), at(t1, h1, u1, 0));
      };
      for (int s = 0; s < 3; s++) strip(s * (kCell - kRim) / 3, lo + (hi - lo) * s / 3, (s + 1) * (kCell - kRim) / 3, lo + (hi - lo) * (s + 1) / 3, best + s * (dy * N + dx), 0, kCell);
      strip(kCell - kRim, hi, kCell, hi, y * N + x, kCell - kRim, kCell);
      return true;
    }
    return false;
  };
  // Where one looks into the room from above: its floor, and around it as far as the walls lean out.
  {
    const int W = w_ * 8;
    auto hollow = [&](int x, int y) {
      if (!in(x, y)) return false;
      const int i = y * N + x;
      return is_in(x, y) || flank[i] || ramps[i] || front[i] || island(x, y) || (Ledge(attr_[cell(x, y)]) && kind(x, y) == RoomPlan::kWall);
    };
    std::vector<uint8_t> hole(N * N, 0);
    for (int i = 0; i < N * N; i++) hole[i] = hollow(i % N, i / N);
    // Lamps and the like that are drawn inside of a wall do not belong to the floor.
    std::vector<uint8_t> seen(N * N, 0);
    for (int i = 0; i < N * N; i++) {
      if (seen[i] || !hole[i] || plan.kind[i] != RoomPlan::kThing) continue;
      std::vector<int> piece(1, i);
      seen[i] = 1;
      bool floor = false;
      for (size_t q = 0; q < piece.size(); q++)
        for (int k = 0; k < 4; k++) {
          const int nx = piece[q] % N + (k == 0) - (k == 1), ny = piece[q] / N + (k == 2) - (k == 3), j = ny * N + nx;
          if (!in(nx, ny)) continue;
          if (plan.kind[j] == RoomPlan::kThing) { if (!seen[j]) seen[j] = 1, piece.push_back(j); }
          else floor |= hole[j];
        }
      if (!floor) for (int c : piece) hole[c] = 0;
    }
    // Walls that stand free in the room are lower than the lid, or part of a rail.
    seen = hole;
    for (int i = 0; i < N * N; i++) {
      if (seen[i]) continue;
      std::vector<int> piece(1, i);
      seen[i] = 1;
      bool rock = false;
      for (size_t q = 0; q < piece.size(); q++) {
        const int x = piece[q] % N, y = piece[q] / N;
        rock |= plan.kind[piece[q]] == RoomPlan::kOut || plan.area[piece[q]] >= 0 || x == 0 || y == 0 || x == N - 1 || y == N - 1;
        for (int k = 0; k < 4; k++) {
          const int nx = x + (k == 0) - (k == 1), ny = y + (k == 2) - (k == 3);
          if (in(nx, ny) && !seen[ny * N + nx]) seen[ny * N + nx] = 1, piece.push_back(ny * N + nx);
        }
      }
      if (!rock) for (int c : piece) hole[c] = 1;
    }
    auto mark = [&](int x0, int y0, int x1, int y1) {  // pixels of the room
      x0 = std::max(x0 + mx * 8, 0), x1 = std::min(x1 + mx * 8, W), y0 = std::max(y0 + my * 8, 0), y1 = std::min(y1 + my * 8, h_ * 8);
      for (int y = y0; y < y1; y++)
        if (x1 > x0) std::fill(open_.begin() + y * W + x0, open_.begin() + y * W + x1, 1);
    };
    auto closed = [&](int x, int y) { return !in(x, y) || !hole[y * N + x]; };
    for (int i = 0; i < N * N; i++) {
      if (!hole[i]) continue;
      const int x = i % N, y = i / N, X = x * 8, Y = y * 8, out = (int)(lid_h_ * kLeanOut), down_out = (int)(lid_h_ * south_lean);
      auto width = [&](int dx, int dy) {
        int ledge = 0;
        if (is_in(x, y) && !flank[i] && !one_wall(x, y)) depth(x + dx, y + dy, dx, dy, &ledge);
        return (dy ? down_out : out) + ledge * 8;
      };
      if (diagonal(x, y) && (closed(x - 1, y) || closed(x + 1, y))) {
        const bool left = closed(x - 1, y), up = closed(x, y - 1), down = closed(x, y + 1);
        const Lean turn = turning(x, y);
        const float y0 = left == up ? Y + 8.0f : Y, y1 = left == up ? Y : Y + 8.0f, h = lid_h_;  // the edge of the floor
        const float px[4] = { (float)X, X + 8.0f, X + 8 + turn.x[1] * h, X + turn.x[0] * h }, py[4] = { y0, y1, y1 + turn.z[1] * h, y0 + turn.z[0] * h };
        for (int k = 0; k < 8; k++) {
          const int in_from_wall = left ? k : 7 - k;
          mark(X + k, up ? Y + 7 - in_from_wall : Y, X + k + 1, down ? Y + in_from_wall + 1 : Y + 8);
        }
        for (int cy = (int)std::min(py[0], py[1]); cy < std::max(std::max(py[0], py[1]), std::max(py[2], py[3])); cy++)
          for (int cx = (int)std::floor(*std::min_element(px, px + 4)); cx < *std::max_element(px, px + 4); cx++) {
            bool plus = false, minus = false;
            for (int k = 0; k < 4; k++) {
              const int e = (k + 1) & 3;
              const float c = (px[e] - px[k]) * (cy + 0.5f - py[k]) - (py[e] - py[k]) * (cx + 0.5f - px[k]);
              plus |= c > 0.01f, minus |= c < -0.01f;
            }
            if (!(plus && minus)) mark(cx, cy, cx + 1, cy + 1);
          }
        continue;
      }
      const int l = closed(x - 1, y) ? width(-1, 0) : 0, r = closed(x + 1, y) ? width(1, 0) : 0, d = closed(x, y + 1) ? width(0, 1) : 0;
      mark(X - l, Y, X + 8 + r, Y + 8 + d);
    }
  }
  auto dam_rows = [&](int from, int y) {
    for (const auto &d : plan.dams) {
      const float u0 = (mx + d.first) * kCell, v0 = (my + d.second) * kCell;
      for (size_t t = from; t + 2 < verts_.size(); t += 3) {
        const float u = (verts_[t].u + verts_[t + 1].u + verts_[t + 2].u) / 3 - u0, v = (verts_[t].v + verts_[t + 1].v + verts_[t + 2].v) / 3 - v0;
        if (u <= 0 || u >= 10 * kCell || v <= 0 || v >= 4 * kCell) continue;
        const float up = v < 2 * kCell ? 2 * kCell : 4 * kCell;
        for (int k = 0; k < 3; k++) {
          Vertex &p = verts_[t + k];
          p.v -= up;
          if (p.v1 - p.v0 <= kCell) p.v0 -= up, p.v1 -= up;
        }
      }
      if (y != d.second + 3 || !is_in(d.first + 4, y)) continue;
      const float bed = north[y * N + d.first + 4], X = d.first * kCell, V = d.second * kCell, z = V + 4 * kCell + bed, w = 10 * kCell, top = bed + 3 * kCell;
      Quad(point(X, top, z, X, V + kCell, 0, 0, 1), point(X, bed, z, X, V + 4 * kCell, 0, 0, 1), point(X + w, bed, z, X + w, V + 4 * kCell, 0, 0, 1), point(X + w, top, z, X + w, V + kCell, 0, 0, 1));
      Quad(point(X, top, z - kCell, X, V, 0, 1, 0), point(X, top, z, X, V + kCell, 0, 1, 0), point(X + w, top, z, X + w, V + kCell, 0, 1, 0), point(X + w, top, z - kCell, X + w, V, 0, 1, 0));
    }
  };
  // Behind a rail the floor ends above an abyss, and no wall is drawn there. The abyss goes on below the floor.
  // Not where its walls are drawn elsewhere: there they belong to the picture.
  std::vector<uint8_t> open_abyss(N * N, 0);
  auto over_abyss = [&](int i, int j) { return open_abyss[j] && kind(i % N, i / N) == RoomPlan::kThing && inside[i] && !flank[i] && !island(i % N, i / N) && inside[j] && !flank[j] && attr_[cell(j % N, j / N)] == 0x20 && std::min(north[i], south[i]) - north[j] >= 24; };
  {
    std::vector<uint8_t> seen(N * N, 0);
    auto deep = [&](int c) { return inside[c] && !flank[c] && attr_[cell(c % N, c / N)] == 0x20; };
    for (int i = 0; i < N * N; i++) {
      if (seen[i] || !deep(i)) continue;
      std::vector<int> piece(1, i);
      seen[i] = 1;
      int rails = 0, walls = 0;
      for (size_t q = 0; q < piece.size(); q++)
        for (int k = 0; k < 4; k++) {
          const int x = piece[q] % N + (k == 0) - (k == 1), y = piece[q] / N + (k == 2) - (k == 3), j = y * N + x;
          if (!in(x, y)) continue;
          if (deep(j)) { if (!seen[j]) seen[j] = 1, piece.push_back(j); }
          else if (flank[j] || !inside[j]) walls++;
          else if (kind(x, y) == RoomPlan::kThing && north[j] - north[piece[q]] >= 24) rails++;
        }
      if (getenv("PLAN") && rails) fprintf(stderr, "abyss at %d,%d: %d cells, %d rails, %d walls\n", i % N, i / N, (int)piece.size(), rails, walls);
      if (rails > 3 * walls) for (int c : piece) open_abyss[c] = 1;
    }
  }
  std::vector<int> abyss_below(N * N, -1);  // the cell of the abyss that is repeated here
  float abyss_level = 1;  // also below the steps that lead down to it
  for (int turn = 0; turn < 2; turn++)
  for (int i = 0; i < N * N; i++)
    for (int k = 0; k < 4; k++) {
      const int x = i % N, y = i / N, nx = x + (k == 0) - (k == 1), ny = y + (k == 2) - (k == 3), j = ny * N + nx;
      if (!in(nx, ny) || (turn ? !((flank[i] || front[i]) && inside[j] && !flank[j] && north[j] == abyss_level && attr_[cell(nx, ny)] == 0x20) : !over_abyss(i, j))) continue;
      abyss_level = north[j];
      for (int cy = std::max(y - 5, 0); cy <= std::min(y + 5, N - 1); cy++)
        for (int cx = std::max(x - 5, 0); cx <= std::min(x + 5, N - 1); cx++) {
          const int c = cy * N + cx;
          if (abyss_below[c] >= 0 || diagonal(cx, cy) || (!inside[c] && !flank[c] && !front[c]) || (inside[c] && !flank[c] && north[c] <= north[j] + 8)) continue;
          int near = 1 << 20;
          for (int t = 0; t < N * N; t++) {
            const int d = std::abs(t % N - cx) + std::abs(t / N - cy);
            if (d < near && !((t % N ^ cx) & 3) && !((t / N ^ cy) & 1) && inside[t] && !flank[t] && north[t] == north[j] && attr_[cell(t % N, t / N)] == 0x20) near = d, abyss_below[c] = t;
          }
        }
    }
  for (int y = 0; y < N; y++) {
    if (y) dam_rows(row_start_[1].back(), y - 1);
    for (int x = 0; x < N && plan.open_sky && y < 57; x++) border[y * N + x] = 0, front[y * N + x] = 0;
    row_start_[1].push_back((int)verts_.size());
    verts_.insert(verts_.end(), ring_rows[y].begin(), ring_rows[y].end());
    for (int x = 0; x < N; x++) {
      const int i = y * N + x;
      const float X = x * kCell, Y = y * kCell;
      if (flight(x, y)) draw_flight(X, Y, north[i], false);
      // South-facing layer stairs use the same four rows flipped vertically.
      if (built(x, y) && x + 1 < N && y + 3 < N && (s.words[cell(x, y)] & 0x83ff) == 0x807e) {
        bool mirrored = true;
        for (int r = 0; r < 4; r++)
          for (int c = 0; c < 2; c++)
            mirrored &= (s.words[cell(x + c, y + r)] & 0xc3ff) == (0x807e - r * 16 + c * 0x4000);
        if (mirrored && north[i] + 24 == south[i + 3 * N])
          draw_flight(X, Y + 32, south[i + 3 * N], true);
      }
      if (const int t = abyss_below[i]; t >= 0) {
        const float h = north[t] - 0.2f, u = t % N * kCell, v = t / N * kCell;
        Vertex q[4] = { point(X, h, Y + h, u, v, 0, 1, 0), point(X, h, Y + kCell + h, u, v + kCell, 0, 1, 0), point(X + kCell, h, Y + kCell + h, u + kCell, v + kCell, 0, 1, 0), point(X + kCell, h, Y + h, u + kCell, v, 0, 1, 0) };
        for (Vertex &p : q) p.material = kMatAbyss;
        Quad(q[0], q[1], q[2], q[3]);
      }
      if (hollow[i]) {
        const float h = bottom[i], u = (bottom_cell[i] % w_ - mx) * kCell, v = (bottom_cell[i] / w_ - my) * kCell;
        Vertex q[4] = { point(X, h, Y + h, u, v, 0, 1, 0), point(X, h, Y + kCell + h, u, v + kCell, 0, 1, 0), point(X + kCell, h, Y + kCell + h, u + kCell, v + kCell, 0, 1, 0), point(X + kCell, h, Y + h, u + kCell, v, 0, 1, 0) };
        clip(q, u, v, u + kCell, v + kCell);
        Quad(q[0], q[1], q[2], q[3]);
        for (int k = 0; k < 3; k++) {  // the walls it ends at: north, west, east
          const int dx = k == 1 ? -1 : k == 2 ? 1 : 0, dy = k == 0 ? -1 : 0, j = i + dy * N + dx;
          if (!in(x + dx, y + dy) || hollow[j] || room.low[j]) continue;
          const int va = (y + 0) * (N + 1) + x + (dx > 0), vb = k ? va + N + 1 : va + 1;
          const float ha = flank[j] ? flank_height[va] : inside[j] ? k ? north[j] : south[j] : 0, hb = flank[j] ? flank_height[vb] : inside[j] ? south[j] : 0;
          if (std::max(ha, hb) < h + 1) continue;
          const float xa = X + (dx > 0) * kCell, xb = k ? xa : X + kCell, zb = k ? Y + kCell : Y;
          if (!k && flank[j]) {  // the end of a slope, it looks like its last row
            const float u = (x + dx) * kCell, v = Y - 0.5f;
            Quad(point(X, ha, Y + ha, u, v, 0, 0, 1), point(X, h, Y + h, u, v, 0, 0, 1), point(X + kCell, h, Y + h, u + kCell, v, 0, 0, 1), point(X + kCell, hb, Y + hb, u + kCell, v, 0, 0, 1));
            continue;
          }
          const int from = donor(x + dx, y + dy, dx, dy);
          for (int s = 0; s < 3; s++) {
            const int c = from < 0 ? j : from + s * (dy * N + dx);
            const float cu = c % N * kCell, cv = c / N * kCell, a0 = h + (ha - h) * s / 3, a1 = h + (ha - h) * (s + 1) / 3, b0 = h + (hb - h) * s / 3, b1 = h + (hb - h) * (s + 1) / 3;
            const float in0 = dx > 0 ? 0 : kCell, in1 = kCell - in0;
            Quad(point(xa, a1, Y + a1, k ? cu + in1 : cu, cv, -(float)dx, 0, dy ? 1 : 0), point(xa, a0, Y + a0, k ? cu + in0 : cu, k ? cv : cv + kCell, -(float)dx, 0, dy ? 1 : 0),
                 point(xb, b0, zb + b0, k ? cu + in0 : cu + kCell, cv + kCell, -(float)dx, 0, dy ? 1 : 0), point(xb, b1, zb + b1, k ? cu + in1 : cu + kCell, k ? cv + kCell : cv, -(float)dx, 0, dy ? 1 : 0));
          }
        }
        if (flank[i]) {
          room_high_[cell(x, y)] = room_low_[cell(x, y)] = h;
          continue;
        }
      }
      if (plan.blank[i] && !island(x, y)) continue;  // the way behind a door, nothing is drawn there
      if (island(x, y) || flank[i]) {  // the slopes, or a platform:  // rises on all sides, upright in the south like it is drawn
        if (!host[i] && !flank[i]) continue;
        if (!flank[i] && octagon_of[i] >= 0) {
          const Octagon &o = octagons[octagon_of[i]];
          const float wide = 2.5f;  // as the slope is drawn; in the south it stands upright then
          auto rise = [&](float vx, float vy) {
            const float t = std::min({ vx - o.x0, o.x1 - vx, vy - o.y0, o.y1 - vy, vx + vy - o.a, o.b - vx - vy, vx - vy - o.c, o.d - vx + vy });
            return stand[i] + kCell * std::max(0.0f, std::min(t, wide));
          };
          for (int part = 0; part < 4; part++) {
            const float px = x + (part & 1) * 0.5f, py = y + (part >> 1) * 0.5f;
            Vertex q[4];
            for (int k = 0; k < 4; k++) {
              const float vx = px + (k > 1) * 0.5f, vy = py + (k == 1 || k == 2) * 0.5f, h = rise(vx, vy);
              q[k] = point(vx * kCell, h, vy * kCell + h, vx * kCell, vy * kCell, 0, 1, 0);
            }
            const int s = std::fabs(q[0].y - q[2].y) > std::fabs(q[1].y - q[3].y) ? 1 : 0;
            for (int half = 0; half < 2; half++) {
              Vertex t[3] = { q[s], q[(s + 1 + half) & 3], q[(s + 2 + half) & 3] };
              const float ax = t[1].x - t[0].x, ay = t[1].y - t[0].y, az = t[1].z - t[0].z, bx = t[2].x - t[0].x, by = t[2].y - t[0].y, bz = t[2].z - t[0].z;
              const float nx = ay * bz - az * by, ny = az * bx - ax * bz, nz = ax * by - ay * bx;
              const float size = std::max(std::sqrt(nx * nx + ny * ny + nz * nz), 1e-4f);
              for (Vertex &p : t) p.nx = nx / size, p.ny = ny / size, p.nz = nz / size, p.material = kMatPlatform;
              verts_.insert(verts_.end(), { t[0], t[1], t[2] });
            }
          }
          // Between the steps of its cells and the straight edge a triangle of the cell beside it is left.
          auto corner_piece = [&](int ax, int ay, int bx, int by, int cx, int cy) {
            if ((bx - ax) * (cy - ay) - (by - ay) * (cx - ax) > 0) std::swap(bx, cx), std::swap(by, cy);
            const int at[3][2] = { { ax, ay }, { bx, by }, { cx, cy } };
            Vertex t[3];
            for (int k = 0; k < 3; k++) {
              const float h = rise((float)at[k][0], (float)at[k][1]);
              t[k] = point(at[k][0] * kCell, h, at[k][1] * kCell + h, at[k][0] * kCell, at[k][1] * kCell, 0, 1, 0);
            }
            const float ux = t[1].x - t[0].x, uy = t[1].y - t[0].y, uz = t[1].z - t[0].z, wx = t[2].x - t[0].x, wy = t[2].y - t[0].y, wz = t[2].z - t[0].z;
            const float nx = uy * wz - uz * wy, ny = uz * wx - ux * wz, nz = ux * wy - uy * wx, size = std::max(std::sqrt(nx * nx + ny * ny + nz * nz), 1e-4f);
            for (Vertex &p : t) p.nx = nx / size, p.ny = ny / size, p.nz = nz / size, p.material = kMatPlatform, verts_.push_back(p);
          };
          auto mine = [&](int cx, int cy) { return in(cx, cy) && octagon_of[cy * N + cx] == octagon_of[i]; };
          if (x + y == o.a && mine(x + 1, y - 1)) corner_piece(x, y, x + 1, y - 1, x + 1, y);
          if (x + y + 2 == o.b && mine(x + 1, y - 1)) corner_piece(x + 1, y, x + 1, y + 1, x + 2, y);
          if (x - y - 1 == o.c && mine(x + 1, y + 1)) corner_piece(x, y + 1, x + 1, y + 2, x + 1, y + 1);
          if (x + 1 - y == o.d && mine(x + 1, y + 1)) corner_piece(x + 1, y, x + 2, y + 1, x + 1, y + 1);
          room_high_[cell(x, y)] = rise(x + 0.5f, (float)y), room_low_[cell(x, y)] = rise(x + 0.5f, y + 1.0f);
          continue;
        }
        auto rise = [&](int vx, int vy) {
          if (flank[i] && cheek[i]) return vy > y ? south[i + cheek[i]] : north[i + cheek[i]];
          if (flank[i]) return flank_height[vy * (N + 1) + vx];
          const int far = (int)tall_top;
          float d = tall_top, top = 99;  // the way to the floor around it, and to its flat top
          for (int cy = vy - far - 1; cy <= vy + far; cy++)
            for (int cx = vx - far - 1; cx <= vx + far; cx++) {
              const bool rim = island(cx, cy) && (kind(cx, cy) == RoomPlan::kWall || kind(cx, cy) == RoomPlan::kDoor);
              if (rim) continue;
              const float dx = std::max(std::max(cx - vx, vx - cx - 1), 0), dy = std::max(std::max(cy - vy, vy - cy - 1), 0);
              float &way = island(cx, cy) ? top : d;
              way = std::min(way, std::sqrt(dx * dx + dy * dy));
            }
          if (top < 99) return stand[i] + kCell * 3 * d / std::max(d + top, 0.01f);
          return stand[i] + kCell * d;
        };
        Vertex q[4];
        for (int k = 0; k < 4; k++) {
          const int vx = x + (k > 1), vy = y + (k == 1 || k == 2);
          const float h = rise(vx, vy);
          const int like = slope_like[i] >= 0 ? slope_like[i] : i;
          q[k] = point(vx * kCell, h, vy * kCell + h, (vx - x + like % N) * kCell, (vy - y + like / N) * kCell, 0, 1, 0);
        }
        const float dx = (q[3].y - q[0].y + q[2].y - q[1].y) / 16, dy = (q[1].y - q[0].y + q[2].y - q[3].y) / 16, ny = std::max(1 + dy, 0.02f), len = std::sqrt(dx * dx + ny * ny + dy * dy);
        for (Vertex &p : q) p.nx = -dx / len, p.ny = ny / len, p.nz = -dy / len, p.material = flank[i] ? kMatGround : kMatPlatform;
        if (steep(x, y, q)) {
          room_high_[cell(x, y)] = (q[0].y + q[3].y) / 2, room_low_[cell(x, y)] = (q[1].y + q[2].y) / 2;
          continue;
        }
        if (cheek[i]) {  // its outer side
          const int a = cheek[i] < 0 ? 3 : 0, b = cheek[i] < 0 ? 2 : 1, v = y * (N + 1) + x + (cheek[i] < 0);
          const float la = flank_height[v], lb = flank_height[v + N + 1], n = -(float)cheek[i];
          if (q[a].y > la + 0.5f || q[b].y > lb + 0.5f) {
            const float u0 = x * kCell + (cheek[i] < 0 ? 7.5f : 0.5f);
            Vertex w[4] = { q[a], q[b], q[b], q[a] };
            for (Vertex &p : w) p.nx = n, p.ny = p.nz = 0, p.u = q[a].u + u0 - (x + (cheek[i] < 0)) * kCell;
            w[2].z -= q[b].y - std::min(lb, q[b].y), w[2].y = std::min(lb, q[b].y), w[3].z -= q[a].y - std::min(la, q[a].y), w[3].y = std::min(la, q[a].y);
            Quad(w[0], w[1], w[2], w[3]);
          }
        }
        if (flank[i] && bevel[i]) {  // only the half within the edge
          const int out = is_wall(x - 1, y) ? is_wall(x, y - 1) ? 0 : 1 : is_wall(x, y - 1) ? 3 : 2;
          for (int k = 1; k < 4; k++) verts_.push_back(q[(out + k) & 3]);
        } else if (!flank[i]) {  // each half in its own light, so that the flat top stays bright up to its edge
          const int s = std::fabs(q[0].y - q[2].y) > std::fabs(q[1].y - q[3].y) ? 1 : 0;
          for (int half = 0; half < 2; half++) {
            Vertex t[3] = { q[s], q[(s + 1 + half) & 3], q[(s + 2 + half) & 3] };
            const float ax = t[1].x - t[0].x, ay = t[1].y - t[0].y, az = t[1].z - t[0].z, bx = t[2].x - t[0].x, by = t[2].y - t[0].y, bz = t[2].z - t[0].z;
            float nx = ay * bz - az * by, ny = az * bx - ax * bz, nz = ax * by - ay * bx;
            const float size = std::max(std::sqrt(nx * nx + ny * ny + nz * nz), 1e-4f) * (ny < 0 ? -1 : 1);
            for (Vertex &p : t) p.nx = nx / size, p.ny = ny / size, p.nz = nz / size;
            verts_.insert(verts_.end(), { t[0], t[1], t[2] });
          }
        } else if (std::fabs(q[0].y - q[2].y) > std::fabs(q[1].y - q[3].y)) Quad(q[1], q[2], q[3], q[0]);
        else Quad(q[0], q[1], q[2], q[3]);
        room_high_[cell(x, y)] = (q[0].y + q[3].y) / 2, room_low_[cell(x, y)] = (q[1].y + q[2].y) / 2;
        for (int k = 0; k < 4 && flank[i]; k++) {  // no gap between the slope and the black ground of an abyss
          const int dx = (k == 0) - (k == 1), dy = (k == 2) - (k == 3), j = i + dy * N + dx;
          if (!in(x + dx, y + dy) || abyss[j] <= 0 || flank[j]) continue;
          const float xa = X + (dx > 0) * kCell, xb = dx ? xa : X + kCell, za = Y + (dy > 0) * kCell, zb = dy ? za : Y + kCell, h = north[j];
          const float u = (x + dx) * kCell + 4, v = (y + dy) * kCell + 4;
          Quad(point(xa, h, za + h, u, v, -(float)dx, 0.3f, -(float)dy), point(xa, h - abyss[j], za + h - abyss[j], u, v, -(float)dx, 0.3f, -(float)dy),
               point(xb, h - abyss[j], zb + h - abyss[j], u, v, -(float)dx, 0.3f, -(float)dy), point(xb, h, zb + h, u, v, -(float)dx, 0.3f, -(float)dy));
        }
        if (!flank[i]) continue;
      }
      if (!flank[i] && (is_in(x, y) || border[i])) {
        const int t = brink_like[i] >= 0 ? cell(brink_like[i] % N, brink_like[i] / N) : is_in(x, y) ? floor_cell(x, y) : cell(x, y);
        const float u = (t % w_ - mx) * kCell, v = (t / w_ - my) * kCell;
        float a = north[i], b = south[i];
        if (!is_in(x, y)) a = border_height(border[i] - 1, i), b = border_height(border[i], i);
        const float slope = a - b, len = std::sqrt((kCell - slope) * (kCell - slope) + slope * slope);
        const float ny = (kCell - slope) / len, nz = slope / len;
        Vertex q[4] = { point(X, a, Y + a, u, v, 0, ny, nz), point(X, b, Y + kCell + b, u, v + kCell, 0, ny, nz),
                        point(X + kCell, b, Y + kCell + b, u + kCell, v + kCell, 0, ny, nz), point(X + kCell, a, Y + a, u + kCell, v, 0, ny, nz) };
        const int slant = is_in(x, y) ? kind(x, y) == RoomPlan::kSlope && border[i + N] == 1 ? tilt[i + N] : 0 : tilt[i];
        int like_wall = -1;
        if (!is_in(x, y) || slant)
          for (int k = 0; k < 4; k++) {
            const bool left = k < 2, lower = k == 1 || k == 2;
            const int j = is_in(x, y) ? i + N : i;
            const float far = border[i] - 1 + lower + (slant && (slant > 0) == left ? 1.0f : 0.0f), d = is_in(x, y) ? std::max(far, 0.0f) : std::min(far, (float)reach[j]);
            const float up = far > d && !is_in(x, y) ? far - d : 0;  // the outer edge runs diagonally too
            const float e = std::abs(corner[i]) * kCell, side = corner[i] && !is_in(x, y) ? std::fabs(q[k].x - x0_ - mx * kCell - e) / kCell : 0;
            const float h = border_height(std::max(d, side), j, !left), edge = Y + (lower ? kCell : 0) - far * kCell;
            q[k].y = h, q[k].v -= up * kCell;
            q[k].z = y0_ + my * kCell + ((is_in(x, y) ? Y + (lower ? kCell : 0) - d * kCell : edge) + lean(d, j, bend[j].z[!left]) * kCell + (full[j] ? std::min(h, 0.0f) : foot[j * 2 + !left]));
            q[k].x += bend[j].x[!left] * std::max(d - full[j], 0.0f) * kCell;
            if (side > 0) q[k].x = x0_ + mx * kCell + e + (corner[i] > 0 ? -1 : 1) * lean(side, j, kLeanOut) * kCell;
            if (slant && !full[j]) {
              const Lean &t = bend[j];
              const int from = !is_in(x, y) && (k == 0 || like_wall >= 0) ? like_wall = stones(x, y, reach[j]) : -1;
              if (from >= 0) q[k].u = mx * kCell + from % N * kCell + along(t, X) + (left ? 0 : kCell * 1.41421f) + t.x[!left] * d * kCell * 0.7071f, q[k].v = (my + from / N) * kCell - d * kCell;
              else q[k].u += d * kCell * t.across + t.slide + t.x[!left] * d * kCell / 2, q[k].v += -d * kCell / 2 + (t.slide + t.x[!left] * d * kCell / 2) * t.rise;
            }
            if (!is_in(x, y) && d > full[j]) q[k].nx = 0, q[k].ny = 0.37f, q[k].nz = 0.93f;
          }
        if (t != cell(x, y)) clip(q, u, v, u + kCell, v + kCell);
        const bool bottomless = is_in(x, y) && open_abyss[i] && a == abyss_level && b == a;  // nothing is there to cast a shadow on
        for (Vertex &p : q) p.material = bottomless ? kMatAbyss : kind_[t] == kWater ? kMatWater : !is_in(x, y) && !ramps[i] ? kMatSouth : kMatGround;
        // At a corner that points into the room it ends where the wall beside it begins. The drawing there
        // already shows the stones of that wall: take them from further away.
        int ends = 0, edge_at = 0;
        if (!is_in(x, y) && !slant && !corner[i] && !ramps[i] && !full[i])
          for (int s = -1; s <= 1 && !ends; s += 2)
            for (int t = 1; t <= reach[i] && !ends; t++) {
              if (outer(x + s * t, y - border[i] + 1, -s)) {
                ends = s, edge_at = (x + s * t + (s < 0)) * (int)kCell;
                const int far = (reach[i] + 3) / 4 * 4, from = i - s * far;
                if (kind(x, y) == RoomPlan::kWall && plain(x - s * far, y) && border[from] == border[i] && !corner[from] && !tilt[from] && !ramps[from])
                  for (Vertex &p : q) p.u -= s * far * kCell;
              } else if (border[i + s * t] != border[i]) break;
            }
        const size_t first = verts_.size();
        if (is_in(x, y) && ring_edges[i] == kSlant && is_wall(x, y + 1)) {  // only the half within the wall
          const int out = is_wall(x - 1, y) ? 1 : 2;
          for (int k = 1; k < 4; k++) verts_.push_back(q[(out + k) & 3]);
        } else if (plan.open_sky && is_in(x, y) && kind(x, y) == RoomPlan::kSlope) {
          const int out = is_wall(x - 1, y) ? 0 : 3;
          for (int k = 1; k < 4; k++) verts_.push_back(q[(out + k) & 3]);
        } else if (slant < 0 || corner[i] > 0) Quad(q[1], q[2], q[3], q[0]);  // corners fold along their diagonal
        else Quad(q[0], q[1], q[2], q[3]);
        if (ends) cut_off(first, ends, kLeanOut, 0, ends * (x0_ + mx * kCell + edge_at));
      }
      if (!is_in(x, y) && !ramps[i]) continue;
      // Where a slope beside it ends higher than this floor, as next to stairs, a wall goes up to it.
      if (y > 0 && !flank[i] && flank[i - N] && kind(x, y) == RoomPlan::kFloor && attr_[cell(x, y)] != 0x20) {
        const int v = y * (N + 1) + x;
        const float h = north[i], l0 = std::max(flank_height[v] - h, 0.0f), l1 = std::max(flank_height[v + 1] - h, 0.0f);
        if (l0 + l1 > 0.5f) Quad(point(X, h + l0, Y + h + l0, X, Y - l0, 0, 0, 1), point(X, h, Y + h, X, Y, 0, 0, 1), point(X + kCell, h, Y + h, X + kCell, Y, 0, 0, 1), point(X + kCell, h + l1, Y + h + l1, X + kCell, Y - l1, 0, 0, 1));
      }
      for (int dx = -1; dx < 2; dx += 2) {
        const int j = i + dx, past = kind(x, y) == RoomPlan::kSteps, v = y * (N + 1) + x + (dx > 0) + past * dx, w = v + N + 1;  // past: the posts of the stairs
        if (!in(x + 2 * dx, y) || flank[i] || !flank[j] || (past && !flank[j + dx]) || (!past && kind(x, y) != RoomPlan::kFloor) || attr_[cell(x, y)] == 0x20) continue;
        const float l0 = std::max(flank_height[v] - north[i], 0.0f), l1 = std::max(flank_height[w] - south[i], 0.0f), e = X + (dx > 0 ? kCell : 0) + past * dx * kCell, h0 = north[i], h1 = south[i];
        if (l0 + l1 < 0.5f) continue;
        Quad(point(e, h0 + l0, Y + h0 + l0, e + dx * l0, Y, -(float)dx, 0, 0), point(e, h0, Y + h0, e, Y, -(float)dx, 0, 0), point(e, h1, Y + kCell + h1, e, Y + kCell, -(float)dx, 0, 0), point(e, h1 + l1, Y + kCell + h1 + l1, e + dx * l1, Y + kCell, -(float)dx, 0, 0));
      }
      const float low = north[i];
      // Down to a lower floor right beside it.
      for (int k = 0; k < 3; k++) {
        const int dx = k == 0 ? -1 : k == 1 ? 1 : 0, dy = k == 2;
        const int j = (y + dy) * N + x + dx;
        // A slope can end at the edge without having reached the upper floor, as beside a bridge or where it turns.
        bool gap = !flank[i] && !hollow[i] && is_in(x, y) && in(x + dx, y + dy) && flank[j] && !cut_slope[j] && !(beside[j] & (dx < 0 ? 1 : dx > 0 ? 2 : 8));
        if (gap) {
          const int v = (y + dy) * (N + 1) + x + (dx > 0), w = dy ? v + 1 : v + N + 1;
          gap = flank_height[v] + flank_height[w] < (dy ? south[i] : north[i]) + south[i] - 1;
        }
        if (!flank[i] && is_in(x, y) && in(x + dx, y + dy) && flank[j] && (cut_slope[j] || gap)) {  // the side of the upper floor above that slope
          const int v = (y + dy) * (N + 1) + x + (dx > 0), w = dy ? v + 1 : v + N + 1;
          const float h0 = dy ? south[i] : north[i], h1 = south[i], l0 = flank_height[v], l1 = flank_height[w];
          if (h0 + h1 > l0 + l1 + 1) {
            // A bridge ends in square piers. Continue the brick courses of the
            // fascia straight down, instead of stretching the diagonal corner.
            if (dy && cut_slope[j] && Ledge(attr_[cell(x, y + 1)]) && h0 == h1) {
              const float base = std::min(l0, l1);
              for (float h = h0; h > base; h -= kCell) {
                const float end = std::max(base, h - kCell);
                auto brick = [&](float u, float height) {
                  return point(X + u, height, Y + kCell + h0, X + u, Y + kCell + h - height, 0, 0, 1);
                };
                Quad(brick(0, h), brick(0, end), brick(kCell, end), brick(kCell, h));
              }
              continue;
            }
            int from = gap || is_dark(j) ? donor(x, y, -dx, -dy) : -1;
            if (gap && from >= 0 && abyss[i] > 0 && !Ledge(attr_[cell(from % N - 2 * dx, from / N - 2 * dy)])) from = -1;  // the walls of the room are bright
            const float xa = X + (dx > 0 ? kCell : 0), xb = dy ? X + kCell : xa, za = dy ? Y + kCell : Y, zb = Y + kCell;
            for (int s = 0; s < 3; s++) {
              const int c = from < 0 ? j : from - std::min(s, 1) * (dy * N + dx);  // the third one has a bright edge
              const float a0 = std::max(l0, h0 - (3 - s) * kCell), a1 = std::max(l0, h0 - (2 - s) * kCell), b0 = std::max(l1, h1 - (3 - s) * kCell), b1 = std::max(l1, h1 - (2 - s) * kCell);
              if (a1 - a0 + b1 - b0 < 0.1f) continue;
              const float cu = c % N * kCell, cv = c / N * kCell, ta = a1 - a0, tb = b1 - b0;  // the lowest rows of a cell are cut off
              auto at = [&](float px, float h, float z, float along, float up) { return point(px, h, z, dy ? cu + along : dx < 0 ? cu + kCell - up : cu + up, dy ? cv + up : cv + along, dx, 0, dy); };
              const float lean = dy ? 0 : 1;  // at the sides the lower floor lies further north, like everything that is lower
              Quad(at(xa, a1, za + h0 + lean * (a1 - h0), 0, 0), at(xa, a0, za + h0 + lean * (a0 - h0), 0, ta), at(xb, b0, zb + h1 + lean * (b0 - h1), kCell, tb), at(xb, b1, zb + h1 + lean * (b1 - h1), kCell, 0));
            }
          }
          continue;
        }
        const bool past = is_in(x + dx, y + dy) && beside[j] & (dx < 0 ? 1 : dx > 0 ? 2 : 8);
        const bool open = hollow[i] && !flank[i] && is_in(x + dx, y + dy) && (flank[j] ? hollow[j] != 0 : room.low[j] != 0);
        if (flank[i] || !is_in(x + dx, y + dy) || (flank[j] && !past && !open)) continue;
        const float h0 = dy ? south[i] : north[i], h1 = south[i];
        if (open) {  // the edge of a bridge
          const float xa = X + (dx > 0 ? kCell : 0), xb = dy ? X + kCell : xa, za = dy ? Y + kCell : Y, zb = Y + kCell, deep = kCell;
          const int from = flank[j] && !is_dark(j) ? j + 2 * (dy * N + dx) : donor(x, y, -dx, -dy), c = from < 0 ? i : from - 2 * (dy * N + dx);  // it is drawn beside it, or like the walls
          const float cu = (c % N) * kCell, cv = (c / N) * kCell, in0 = dx < 0 ? 0 : kCell, in1 = kCell - in0;
          Quad(point(xa, h0, za + h0, dy ? cu : cu + in1, cv, dx, 0, dy), point(xa, h0 - deep, za + h0 - (dy ? 0 : deep), dy ? cu : cu + in0, dy ? cv + kCell : cv, dx, 0, dy),
               point(xb, h1 - deep, zb + h1 - (dy ? 0 : deep), dy ? cu + kCell : cu + in0, cv + kCell, dx, 0, dy), point(xb, h1, zb + h1, dy ? cu + kCell : cu + in1, dy ? cv : cv + kCell, dx, 0, dy));
          continue;
        }
        float l0 = north[j], l1 = dy ? north[j] : south[j];
        if (past)  // down to the foot of that slope
          for (int c = 0; c < 4; c++)
            for (int t = 0, cx = x + dx, cy = y + dy; t < 9 && in(cx, cy) && flank[cy * N + cx]; t++, cx += (c == 0) - (c == 1), cy += (c == 2) - (c == 3))
              for (int e = 0; e < 4; e++) l0 = l1 = std::min(l0, flank_height[(cy + (e >> 1)) * (N + 1) + cx + (e & 1)]);
        if (h0 + h1 < l0 + l1 + 4 || (!past && over_abyss(i, j))) continue;
        const float xa = X + (dx > 0 ? kCell : 0), xb = dy ? X + kCell : xa, za = dy ? Y + kCell : Y, zb = Y + kCell, u = X + (dx > 0 ? 7.5f : 0.5f);
        const int from = h0 + h1 - l0 - l1 >= 24 ? donor(x, y, -dx, -dy) : -1;
        if (from >= 0) {
          for (int s = 0; s < 3; s++) {
            const int c = from - s * (dy * N + dx);
            const float a0 = l0 + (h0 - l0) * s / 3, a1 = l0 + (h0 - l0) * (s + 1) / 3, b0 = l1 + (h1 - l1) * s / 3, b1 = l1 + (h1 - l1) * (s + 1) / 3;
            const float cu = (c % N) * kCell, cv = (c / N) * kCell, in0 = dx < 0 ? 0 : kCell, in1 = kCell - in0;  // from the low to the high side
            Quad(point(xa, a1, za + h0, dy ? cu : cu + in1, cv, dx, 0, dy), point(xa, a0, za + h0, dy ? cu : cu + in0, dy ? cv + kCell : cv, dx, 0, dy),
                 point(xb, b0, zb + h1, dy ? cu + kCell : cu + in0, cv + kCell, dx, 0, dy), point(xb, b1, zb + h1, dy ? cu + kCell : cu + in1, dy ? cv : cv + kCell, dx, 0, dy));
          }
          continue;
        }
        Vertex q[4] = { point(xa, h0, za + h0, dy ? X : u, dy ? Y + 7.5f : Y, dx, 0, dy), point(xa, l0, za + h0, dy ? X : u, dy ? Y + 7.5f : Y, dx, 0, dy),
                        point(xb, l1, zb + h1, dy ? X + kCell : u, dy ? Y + 7.5f : Y + kCell, dx, 0, dy), point(xb, h1, zb + h1, dy ? X + kCell : u, dy ? Y + 7.5f : Y + kCell, dx, 0, dy) };
        Quad(q[0], q[1], q[2], q[3]);
      }
      // The wall in the north, upright above the edge of the floor.
      const bool slope_up = diagonal(x, y) && is_wall(x, y - 1);
      const bool railing = plan.open_sky && y < 57;  // of the balcony, see EmitBalcony
      if (railing && x == 5 && is_in(x, y)) EmitBalcony(s, room, y);
      if (!railing && is_in(x, y) && !(ring_edges[i] & (kNorthEdge | kSlant)) && !(no_edge[i] & kNorthEdge) && is_wall(x, y - 1) && !Ledge(attr_[cell(x, y - 1)])) {
        int ledge, k = depth(x, y - 1, 0, -1, &ledge);
        k = std::min(std::max(k, ledge), ledge + tall);
        const bool in_corner_left = is_wall(x - 1, y) && is_wall(x - 2, y) && (is_wall(x - 3, y) || (flank[i] && kind(x - 3, y) == RoomPlan::kOut)) && is_wall(x - 1, y + 1), in_corner_right = is_wall(x + 1, y) && is_wall(x + 2, y) && (is_wall(x + 3, y) || (flank[i] && kind(x + 3, y) == RoomPlan::kOut)) && is_wall(x + 1, y + 1);
        // Next to a corner that points into the room the upper part belongs to the other wall: take it from further away.
        int tx = x;
        for (int d = 1; d <= k; d++) {
          if (is_in(x + d, y) && is_in(x + d, y - 1) && plain(x - k, y - 1) && is_in(x - k, y)) { tx = x - k; break; }
          if (is_in(x - d, y) && is_in(x - d, y - 1) && plain(x + k, y - 1) && is_in(x + k, y)) { tx = x + k; break; }
        }
        // There it also ends where the wall at the side begins. The stones repeat after four cells.
        int ends = 0, edge_at = 0;
        for (int s = -1; s <= 1 && !ends && !slope_up && !ledge && (flank[i] ? flank_height[y * (N + 1) + x] == 0 && flank_height[y * (N + 1) + x + 1] == 0 : low == 0); s += 2)
          for (int t = 1; t <= k; t++) {
            const int cx = x + s * t;
            bool side_wall = true;
            for (int up = 1; up < 4 && side_wall; up++)
              side_wall = is_in(cx, y - up) && (flank[(y - up) * N + cx] ? flank_height[(y - up) * (N + 1) + cx + (s < 0)] == 0 : north[(y - up) * N + cx] == 0) && !diagonal(cx, y - up) && is_wall(cx - s, y - up) && !Ledge(attr_[cell(cx - s, y - up)]);
            if (side_wall) {
              ends = s, edge_at = (cx + (s < 0)) * (int)kCell;
              tx = x;
              for (int step = 0; step < 4 && tx == x && t <= k; step++) {
                const int far = x - s * (step < 2 ? (k + 3) / 4 * 4 + step * 4 : (k + 1) / 2 * 2 + (step - 2) * 6);
                bool like = is_in(far, y) && !is_in(far, y - k - 1);
                for (int up = 1; up <= k && like; up++) like = plain(far, y - up);
                if (like) tx = far;
              }
              break;
            }
            if (!is_wall(cx, y - 1) || !is_in(cx, y)) break;
          }
        if (kind(x, y - 1) == RoomPlan::kDoor || attr_[cell(x, y - 1)] == 2 || attr_[cell(x, y - 1)] == 0x54) tx = x;
        const float H = k * kCell, u = tx * kCell;
        float yl = Y, yr = Y;
        if (slope_up) {  // a wall that runs diagonally
          if (is_wall(x - 1, y)) yl = Y + kCell;
          else yr = Y + kCell;
        }
        const float nx = (yl - yr) / 11.4f, nz = yl == yr ? 1 : 0.7f;
        const Lean turn = slope_up ? turning(x, y) : Lean{ { 0, 0 }, { 0, 0 }, 0, 0, 0, 0 };
        const int like_wall = slope_up ? stones(x, y, k) : -1;
        if (like_wall >= 0) {
          const float su = like_wall % N * kCell + along(turn, X), sv = like_wall / N * kCell, wide = kCell * 1.41421f;
          Quad(point(X + turn.x[0] * H, low + H, yl + low, su + turn.x[0] * H * 0.7071f, sv - H, nx, 0, nz), point(X, low, yl + low, su, sv, nx, 0, nz),
               point(X + kCell, low, yr + low, su + wide, sv, nx, 0, nz), point(X + kCell + turn.x[1] * H, low + H, yr + low, su + wide + turn.x[1] * H * 0.7071f, sv - H, nx, 0, nz));
        } else if (slope_up) {
          const float su = X + turn.slide, sv = turn.slide * turn.rise, tl = turn.x[0] * H / 2, tr = turn.x[1] * H / 2, side = turn.across * H;
          Quad(point(X + turn.x[0] * H, low + H, yl + low, su + side + tl, yl + sv - H / 2 + tl * turn.rise, nx, 0, nz), point(X, low, yl + low, su, yl + sv, nx, 0, nz),
               point(X + kCell, low, yr + low, su + kCell, yr + sv, nx, 0, nz), point(X + kCell + turn.x[1] * H, low + H, yr + low, su + kCell + side + tr, yr + sv - H / 2 + tr * turn.rise, nx, 0, nz));
        } else {
          Quad(point(X, low + H, yl + low, u, yl - H, nx, 0, nz), point(X, low, yl + low, u, yl, nx, 0, nz),
               point(X + kCell, low, yr + low, u + kCell, yr, nx, 0, nz), point(X + kCell, low + H, yr + low, u + kCell, yr - H, nx, 0, nz));
          if (ends) cut_off(verts_.size() - 6, ends, kLeanOut, 0, ends * (x0_ + mx * kCell + edge_at));
        }
        for (int side = -1; side <= 1; side += 2) {
          if (slope_up || !(side < 0 ? in_corner_left : in_corner_right)) continue;
          int side_ledge;
          const int side_k = depth(x + side, y, side, 0, &side_ledge);  // the wall at the side may be lower
          if (k - ledge < 3 || side_k - side_ledge < (flank[i] ? 2 : 3)) continue;  // only the rest of a slope
          const float top = std::min(H, std::max(std::min(side_k, side_ledge + tall), ledge) * (float)kCell);
          const float e = side < 0 ? X : X + kCell, L = ledge * kCell, reach = L + (top - L) * kLeanOut;
          const float px[4] = { 0, L, reach, 0 }, ph[4] = { 0, L, top, top };  // away from the corner, height
          for (int k = 1; k < 3; k++) {
            Vertex c[3] = { point(e, low, Y + low, e, Y, 0, 0, 1), point(e + side * px[k], low + ph[k], Y + low, e + side * px[k], Y - ph[k], 0, 0, 1), point(e + side * px[k + 1], low + ph[k + 1], Y + low, e + side * px[k + 1], Y - ph[k + 1], 0, 0, 1) };
            verts_.insert(verts_.end(), c, c + 3);
          }
        }
      }
      // The walls at the sides.
      for (int side = -1; side <= 1; side += 2) {
        if (railing || (ring_edges[i] | no_edge[i]) & (side < 0 ? kWestEdge : kEastEdge)) continue;
        if (diagonal(x, y) || kind(x, y) == RoomPlan::kSteps || !is_wall(x + side, y) || Ledge(attr_[cell(x + side, y)]) || (in(x + side, y) && ramps[y * N + x + side])) continue;
        if (in(x + side, y) && front[y * N + x + side] && kind(x, y) == RoomPlan::kThing) continue;
        // Behind a thing that stands in a gap of the wall the wall goes on.
        int fx = x, fy = y;
        while (std::abs(x - fx) < 3 && kind(fx, y) == RoomPlan::kThing) {
          int row = -1;
          for (int d = 1; d < 5 && row < 0; d++)
            for (int s2 = -1; s2 <= 1 && row < 0; s2 += 2)
              if (is_wall(fx, y + s2 * d) && is_in(fx - side, y + s2 * d) && kind(fx, y + s2 * d) == RoomPlan::kWall) row = y + s2 * d;
          if (row < 0) break;
          fx -= side, fy = row;
        }
        int ledge, k = depth(fx + side, fy, side, 0, &ledge);
        const bool endless = k > ledge + tall;  // not a wall of its own but one that runs away from here
        k = std::min(k, ledge + tall);
        int ty = fy, like = -1;
        // Then it is as high as the wall it continues, and looks like it.
        for (int d = 1; d < 7 && endless && like < 0 && fy == y; d++)
          for (int s2 = -1; s2 <= 1 && like < 0; s2 += 2) {
            const int cy = y + s2 * d;
            int other;
            if (!is_in(x, cy) || !is_wall(x + side, cy) || Ledge(attr_[cell(x + side, cy)]) || kind(x + side, cy) == RoomPlan::kDoor) continue;
            const int deep = depth(x + side, cy, side, 0, &other);
            if (deep >= 2 && deep <= ledge + tall && other == ledge && area[cy * N + x] == area[i]) like = cy, k = deep;
          }
        if (like >= 0) ty = like;
        for (int d = 1; d <= k && fy == y && like < 0; d++) {
          if (is_in(x, y + d) && is_in(x + side, y + d) && is_in(x, y - k) && kind(x + side, y - k) == RoomPlan::kWall) {
            const int far = y - (k + 3) / 4 * 4;
            bool same = is_in(x, far);
            for (int c = 1; c <= k && same; c++) same = plain(x + side * c, far);
            ty = same ? far : y - k;
            break;
          }
          if (is_in(x, y - d) && is_in(x + side, y - d) && is_in(x, y + k) && kind(x + side, y + k) == RoomPlan::kWall) { ty = y + k; break; }
        }
        if (kind(x + side, y) == RoomPlan::kDoor) ty = y;
        const float e = fx * kCell + (side > 0 ? kCell : 0), v = ty * kCell;
        // Below a corner that points into the room the wall rises like the line drawn there.
        int start = 99;
        for (int d = 0; d < k + 4 && start == 99 && fy == y; d++) {
          const bool here = is_in(x, y - d - 1) || (in(x, y - d - 1) && (ramps[(y - d - 1) * N + x] || flank[(y - d - 1) * N + x] || front[(y - d - 1) * N + x]));
          if (!here) break;
          if (is_in(x + side, y - d - 1) || (in(x + side, y - d - 1) && ramps[(y - d - 1) * N + x + side])) start = d;
        }
        auto strip = [&](float d0, float h0, float x0, float d1, float h1, float x1) {  // distances from the edge in the drawing, heights, places
          const float ny = std::fabs(x1 - x0), nx = -side * (h1 - h0), len = std::sqrt(nx * nx + ny * ny);
          Vertex q[4] = { point(x1, h1, Y + std::min(h1, 0.0f), e + side * d1, v, nx / len, ny / len, 0), point(x0, h0, Y + std::min(h0, 0.0f), e + side * d0, v, nx / len, ny / len, 0),
                          point(x0, h0, Y + kCell + std::min(h0, 0.0f), e + side * d0, v + kCell, nx / len, ny / len, 0), point(x1, h1, Y + kCell + std::min(h1, 0.0f), e + side * d1, v + kCell, nx / len, ny / len, 0) };
          Quad(q[0], q[1], q[2], q[3]);
        };
        if (start < 99) {  // a small notch in the southern border
          int rows = start;
          while (rows < 4 && is_in(x, y + rows - start) && is_wall(x + side, y + rows - start)) rows++;
          if (rows <= 2) continue;
        }
        if (ramps[i]) ledge = 0, k = std::min(k, tall);
        if (one_wall(x, y)) ledge = 0;
        const float L = ledge * kCell, H = (k - ledge) * kCell;
        if (ledge && is_wall(x, y - 1))
          verts_.insert(verts_.end(), { point(e, -L, Y - L, e, Y, 0, 1, 0), point(e + side * L, 0, Y, e + side * L, Y, 0, 1, 0), point(e + side * L, 0, Y - L, e + side * L, Y - L, 0, 1, 0) });
        if (ledge) strip(0, -L, e, L, 0, e + side * L);
        if (H > 0 && start < 99 && !ledge && fx == x && outer(x, y - start, side)) {  // both walls meet in one edge
          const int far = (k + 3) / 4 * 4;
          float v2 = Y;
          if (start < k && kind(x + side, y) == RoomPlan::kWall && is_in(x, y + far) && kind(x + side, y + far) == RoomPlan::kWall && kind(x + side * k, y + far) == RoomPlan::kWall) v2 += far * kCell;
          const size_t first = verts_.size();
          Quad(point(e + side * H * kLeanOut, H, Y, e + side * H, v2, -side * 0.93f, 0.37f, 0), point(e, 0, Y, e, v2, -side * 0.93f, 0.37f, 0),
               point(e, 0, Y + kCell, e, v2 + kCell, -side * 0.93f, 0.37f, 0), point(e + side * H * kLeanOut, H, Y + kCell, e + side * H, v2 + kCell, -side * 0.93f, 0.37f, 0));
          cut_off(first, 0, south_lean, -1, -(y0_ + (my + y - start) * kCell));
        } else if (H > 0 && start < 99) {
          const float most = flank[i] && endless && like < 0 ? std::min(kBorder, H) : H;  // beside a slope only the border goes on
          const float a = std::min(kBorder + start * kCell, most), b = std::min(kBorder + (start + 1) * kCell, most), h0 = ledge ? 0 : low, nx = -side * 0.93f;
          Quad(point(e + side * (L + a * kLeanOut), h0 + a, Y + std::min(h0, 0.0f), e + side * (L + a), v, nx, 0.37f, 0), point(e + side * L, h0, Y + std::min(h0, 0.0f), e + side * L, v, nx, 0.37f, 0),
               point(e + side * L, h0, Y + kCell + std::min(h0, 0.0f), e + side * L, v + kCell, nx, 0.37f, 0), point(e + side * (L + b * kLeanOut), h0 + b, Y + kCell + std::min(h0, 0.0f), e + side * (L + b), v + kCell, nx, 0.37f, 0));
        } else if (H > 0) {
          const float up = flank[i] && endless && like < 0 ? std::min(kBorder, H) : H;
          strip(L, ledge ? 0 : low, e + side * L, L + up, (ledge ? 0 : low) + up, e + side * (L + up * kLeanOut));
        }
      }
    }
  }
  verts_.insert(verts_.end(), ring_rows[N].begin(), ring_rows[N].end());
  while ((int)row_start_[1].size() <= h_) row_start_[1].push_back((int)verts_.size());

  // Floor and walls of a room as one height map that lies on the drawing. Every pixel only
  // gets a height and is moved there along the way the game draws height, (x, h, y + h), so no picture can end up
  // on the wrong surface. The height is that of the floor, and in a wall it rises by one for each pixel away from
  // the floor: a wall is as high as it is drawn.
  const int kDeep = kCampDeep;  // and the height of its wall, a third more than in the dungeons
  if (Hd2dHeightMap() && !open_sky_) {  // the balcony of Agahnim has no walls, only pillars and rails in the open sky
    const int kStep = 2, G = N * 8 / kStep + 1, per = 8 / kStep;
    // A doorway reaches one row into the room: two posts with the way between them, in one line with the wall around.
    // It is part of the wall. Counted as floor, the wall next to it would start to rise too late and bend around it.
    std::vector<uint8_t> frame(N * N, 0);
    for (int y = 0; y < N; y++)
      for (int x = 0; x < N; x++)
        for (int down = 0; down < 2; down++) {  // the line runs along a row, or down a column
          const int dx = !down, dy = down;
          auto kind = [&](int k) { return in(x + k * dx, y + k * dy) ? plan.kind[(y + k * dy) * N + x + k * dx] : (int)RoomPlan::kOut; };
          auto open = [&](int k) { return kind(k) != RoomPlan::kWall && kind(k) != RoomPlan::kOut && kind(k) != RoomPlan::kDoor; };
          if (kind(0) != RoomPlan::kThing || open(-1)) continue;
          int n = 1;
          while (n < 5 && open(n)) n++;
          if (n < 3 || n > 4 || kind(n - 1) != RoomPlan::kThing) continue;
          bool door = false;
          for (int k = 1; k < n - 1; k++)
            for (int side = -1; side <= 1; side += 2) {
              const int tx = x + k * dx + side * dy, ty = y + k * dy + side * dx;
              door |= in(tx, ty) && plan.kind[ty * N + tx] == RoomPlan::kDoor;
            }
          if (door)
            for (int k = 0; k < n; k++) frame[(y + k * dy) * N + x + k * dx] = 1;
        }
    // The end of a pillar that runs into a wall stands between wall cells only: it is part of that wall, not floor.
    for (int y = 1; y < N; y++)
      for (int x = 1, n; x < N - 1; x += n) {
        for (n = 0; x + n < N - 1 && plan.kind[y * N + x + n] == RoomPlan::kThing && attr_[cell(x + n, y)] == 0x27 && plan.kind[(y - 1) * N + x + n] == RoomPlan::kWall;) n++;
        if (n && n <= 2 && plan.kind[y * N + x - 1] == RoomPlan::kWall && plan.kind[y * N + x + n] == RoomPlan::kWall)
          for (int k = 0; k < n; k++) frame[y * N + x + k] = 1;
        if (!n) n = 1;
      }
    auto is_floor = [&](int x, int y) {
      if (!in(x, y) || area[y * N + x] < 0) return false;
      const int k = plan.kind[y * N + x];
      if (frame[y * N + x]) return false;
      return k != RoomPlan::kWall && k != RoomPlan::kDoor && k != RoomPlan::kOut && k != RoomPlan::kSlope;
    };
    auto outside = [&](int x, int y) { return !in(x, y) || plan.kind[y * N + x] == RoomPlan::kOut; };
    {
      int w = N, e = 0, n = N, south = 0;
      for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++)
          if (is_floor(x, y)) w = std::min(w, x), e = std::max(e, x + 1), n = std::min(n, y), south = std::max(south, y + 1);
      if (e > w) mid_x = (w + e) * 4.0f, mid_z = (n + south) * 4.0f;
    }
    auto pit = [&](int x, int y) { return is_floor(x, y) && attr_[cell(x, y)] == 0x20; };
    std::vector<float> high(G * G, 1e9f), most(G * G, 0), from(G * G, 0);  // from: the floor it is counted from
    std::vector<uint8_t> source(G * G, 0), solid(G * G, 0);  // solid: a wall or a floor touches this point
    std::vector<uint32_t> slant(G * G, 0);  // the levels which have a diagonal wall near this point
    // A diagonal wall is a staircase of cells for the game, but drawn as a straight line: each of its steps is half floor.
    auto step = [&](int x, int y, int sx, int sy) {
      if (!in(x, y) || (plan.kind[y * N + x] != RoomPlan::kWall && plan.kind[y * N + x] != RoomPlan::kSlope)) return false;
      return is_floor(x + sx, y) && is_floor(x, y + sy) && !is_floor(x - sx, y) && !is_floor(x, y - sy);
    };
    auto half = [&](int x, int y, int *sx, int *sy) {
      for (int k = 0; k < 4; k++) {
        const int wx = k & 1 ? 1 : -1, wy = k & 2 ? 1 : -1;
        if (step(x, y, wx, wy) && (step(x - wx, y + wy, wx, wy) || step(x + wx, y - wy, wx, wy))) return *sx = wx, *sy = wy, true;
      }
      return false;
    };
    std::vector<std::pair<float, int>> heap;
    auto push = [&](int i) { heap.push_back({ -high[i], i }), std::push_heap(heap.begin(), heap.end()); };
    for (int j = 0; j < G; j++)
      for (int i = 0; i < G; i++) {
        const int at = j * G + i, px = i * kStep, py = j * kStep;
        for (int k = 0; k < 4; k++) {  // the cells around this point
          const int cx = (px - (k & 1)) >> 3, cy = (py - (k >> 1)) >> 3;
          solid[at] |= !outside(cx, cy);
          if (!is_floor(cx, cy)) continue;
          const int c = cy * N + cx;
          const float h = north[c] + (south[c] - north[c]) * std::min(std::max((py - cy * 8) / 8.0f, 0.0f), 1.0f);
          if (h < high[at]) high[at] = h, from[at] = h, most[at] = std::max(h, 0.0f) + lid_h_, source[at] = 1;
        }
        for (int k = 0; k < 4; k++) {
          const int cx = (px - (k & 1)) >> 3, cy = (py - (k >> 1)) >> 3;
          int sx, sy;
          if (!half(cx, cy, &sx, &sy) || sx * (px - cx * 8 - 4) + sy * (py - cy * 8 - 4) < 0) continue;
          const float h = north[cy * N + cx + sx];
          if (h < high[at] || (h == high[at] && !source[at])) high[at] = h, from[at] = h, most[at] = std::max(h, 0.0f) + lid_h_, source[at] = 1;
        }
        if (source[at]) push(at);
      }
    // Near a diagonal wall the drawn height counts straight up and across, not the nearest way, or it would be half.
    // Only for the floor the wall stands on: a straight corner of another floor close by keeps its own shape.
    auto level = [&](float h) { return 1u << (((int)std::floor(h / 8 + 0.5f) + 16) & 31); };
    for (int y = 0; y < N; y++)
      for (int x = 0; x < N; x++) {
        int sx, sy;
        if (!half(x, y, &sx, &sy)) continue;
        const uint32_t bit = level(north[y * N + x + sx]);
        for (int j = std::max((y - 6) * per, 0); j <= std::min((y + 7) * per, G - 1); j++)
          for (int i = std::max((x - 6) * per, 0); i <= std::min((x + 7) * per, G - 1); i++) slant[j * G + i] |= bit;  // to the outer edge of its ends
      }
    while (!heap.empty()) {
      std::pop_heap(heap.begin(), heap.end());
      const float h = -heap.back().first;
      const int at = heap.back().second;
      heap.pop_back();
      if (h > high[at]) continue;
      for (int k = 0; k < 9; k++) {
        const int i = at % G + k % 3 - 1, j = at / G + k / 3 - 1, to = j * G + i;
        if (i < 0 || j < 0 || i >= G || j >= G || source[to] || !solid[to]) continue;
        const float next = std::min(h + ((slant[to] & level(from[at])) && k % 2 == 0 ? 2 * kStep : kStep), most[at]);  // k even: a diagonal step
        if (next < high[to]) high[to] = next, most[to] = most[at], from[to] = from[at], push(to);
      }
    }
    // A low platform before a northern wall does not lift the wall behind it: its step would run up the wall as a slant
    // and tear the drawing. The wall rises as beside the platform, which only covers its foot.
    {
      auto base = [&](int i, int j) { return source[j * G + i] && j > 0 && !source[(j - 1) * G + i] && solid[(j - 1) * G + i] && !is_floor((i * kStep) >> 3, (j * kStep - 1) >> 3); };
      for (int j = 1; j < G; j++)
        for (int i = 0, n; i < G; i += n) {
          for (n = 0; i + n < G && base(i + n, j);) n++;
          if (!n) { n = 1; continue; }
          float low = 1e9f;
          for (int k = 0; k < n; k++) low = std::min(low, from[j * G + i + k]);
          for (int k = 0; k < n; k++) {
            const int at = j * G + i + k;
            if (from[at] <= low || from[at] - low > kCell) continue;
            for (int up = 1; up <= 6 * per && up <= j && !source[at - up * G] && solid[at - up * G]; up++)
              high[at - up * G] = std::min(std::max(low + up * kStep, from[at]), most[at]);
          }
        }
    }
    // Beyond the walls it stays as high as their outer edge.
    for (int turn = 0; turn < G; turn++) {
      std::vector<std::pair<int, float>> more;
      for (int at = 0; at < G * G; at++) {
        if (high[at] < 1e8f || solid[at]) continue;
        float best = -1e9f;
        for (int k = 0; k < 4; k++) {
          const int i = at % G + (k == 0) - (k == 1), j = at / G + (k == 2) - (k == 3);
          if (i >= 0 && j >= 0 && i < G && j < G && high[j * G + i] < 1e8f) best = std::max(best, high[j * G + i]);
        }
        if (best > -1e8f) more.push_back({ at, best });
      }
      if (more.empty()) break;
      for (const auto &m : more) high[m.first] = m.second;
    }
    for (float &h : high) if (h > 1e8f) h = lid_h_;
    // A block that walls enclose on all sides has a flat top, as high as its straight sides reach. Its slanted corners would
    // reach higher than those otherwise, and it would have jagged folds that cast shadows on it.
    {
      std::vector<uint8_t> seen(G * G, 0);
      for (int first = 0; first < G * G; first++) {
        if (solid[first] || seen[first]) continue;
        std::vector<int> part(1, first);
        std::map<float, int> edge;
        bool open = false;  // it goes on to the end of the room
        seen[first] = 1;
        for (size_t q = 0; q < part.size(); q++)
          for (int k = 0; k < 4; k++) {
            const int i = part[q] % G + (k == 0) - (k == 1), j = part[q] / G + (k == 2) - (k == 3), to = j * G + i;
            if (i < 0 || j < 0 || i >= G || j >= G) open = true;
            else if (solid[to]) edge[high[to]]++;
            else if (!seen[to]) seen[to] = 1, part.push_back(to);
          }
        int points = 0;
        for (const auto &e : edge) points += e.second;
        if (open || !points) continue;
        float level = 0;
        for (const auto &e : edge)  // the lowest height that a good part of the edge has
          if (e.second * 4 >= points) { level = e.first; break; }
        for (int t : part) high[t] = level;
        for (size_t q = 0; q < part.size(); q++)  // and what the corners stick out above it
          for (int k = 0; k < 4; k++) {
            const int i = part[q] % G + (k == 0) - (k == 1), j = part[q] / G + (k == 2) - (k == 3), to = j * G + i;
            if (i >= 0 && j >= 0 && i < G && j < G && high[to] > level && high[to] <= level + kCell) high[to] = level, part.push_back(to);
          }
      }
    }
    // An abyss goes down from its edges as a wall goes up from the floor: what is drawn below the edge of a bridge or
    // at the foot of a wall is more of that wall.
    {
      std::vector<int> depth(G * G, 0), queue;
      for (int at = 0; at < G * G; at++) {
        const int px = at % G * kStep, py = at / G * kStep;
        bool deep = true;
        for (int k = 0; k < 4; k++) {
          const int cx = (px - (k & 1)) >> 3, cy = (py - (k >> 1)) >> 3;
          deep &= pit(cx, cy);
        }
        if (deep) { depth[at] = -1; continue; }
        bool face = false;
        for (int k = 0; k < 4; k++) {
          const int cx = (px - (k & 1)) >> 3, cy = (py - (k >> 1)) >> 3;
          if (!in(cx, cy)) continue;
          face |= plan.kind[cy * N + cx] == RoomPlan::kWall;
          face |= is_floor(cx, cy) && !pit(cx, cy) && (pit(cx, cy + 1) && (py & 7) == 0 && (py >> 3) == cy + 1);
        }
        if (face) queue.push_back(at);
      }
      for (size_t q = 0; q < queue.size(); q++) {
        const int at = queue[q];
        for (int k = 0; k < 9; k++) {
          const int i = at % G + k % 3 - 1, j = at / G + k / 3 - 1, to = j * G + i;
          if (i < 0 || j < 0 || i >= G || j >= G || depth[to] >= 0) continue;
          depth[to] = depth[at] + kStep, queue.push_back(to);
          // counted from the edge, at most as far as a wall is high
          high[to] = depth[to] <= lid_h_ ? high[at] - kStep : high[at];
        }
      }
      for (int at = 0; at < G * G; at++)
        if (depth[at] < 0) high[at] -= lid_h_;  // nothing leads there: as deep as it gets
    }
    // The points of these cells, both edges included, get the height `of` gives for their pixel row.
    auto flat = [&](int x, int y, auto of) {
      for (int j = y * per; j <= (y + 1) * per; j++)
        for (int i = x * per; i <= (x + 1) * per; i++) high[j * G + i] = of(j * kStep);
    };
    // A ledge to jump from, with the abyss beside it: one even face from the floor above to the floor below. By the
    // distance to the floors alone the abyss would pull its sides down and bend it.
    auto ledge = [&](int x, int y) { return in(x, y) && (attr_[cell(x, y)] == 0x28 || attr_[cell(x, y)] == 0x29); };
    for (int y = 0; y < N; y++)
      for (int x = 0, n; x < N; x += n) {
        for (n = 0; ledge(x + n, y);) n++;
        if (!n) { n = 1; continue; }
        std::vector<std::pair<int, int>> ends(n, { -1, -1 });
        bool open = false;
        for (int k = 0; k < n; k++) {
          int above = y - 1, below = y + 1;
          while (above > y - 5 && in(x + k, above) && !is_floor(x + k, above)) above--;
          while (below < y + 5 && in(x + k, below) && !is_floor(x + k, below)) below++;
          if (!is_floor(x + k, above) || !is_floor(x + k, below) || pit(x + k, above) || pit(x + k, below)) continue;
          ends[k] = { above, below };
          for (int row = above + 1; row < below; row++) open |= pit(x - 1, row) || pit(x + n, row);
        }
        for (int k = 0; k < n && open; k++) {
          const int above = ends[k].first, below = ends[k].second;
          if (above < 0) continue;
          const float top = south[above * N + x + k], foot = north[below * N + x + k], y0 = (above + 1) * 8.0f, y1 = below * 8.0f;
          for (int row = above + 1; row < below; row++)
            flat(x + k, row, [&](int py) { return top + (foot - top) * std::min(std::max((py - y0) / std::max(y1 - y0, 1.0f), 0.0f), 1.0f); });
        }
      }
    // A hole in the floor has a rim all around. The southern one is drawn in the hole's own cells: it stays level with
    // the floor. Sunk with the rest of the hole it would disappear behind the floor in front of it.
    auto drawn = [&](int x, int y) {
      const int word = s.words[cell(x, y)];
      int count = 0;
      for (int py = 0; py < 8; py++) {
        const int at = s.bg_tile_addr + (word & 0x3ff) * 16 + (word & 0x8000 ? 7 - py : py);
        const int low = s.vram[at & 0x7fff], up = s.vram[(at + 8) & 0x7fff];
        for (int k = 0; k < 8; k++) {
          const int c = (low >> k & 1) | (low >> (k + 8) & 1) << 1 | (up >> k & 1) << 2 | (up >> (k + 8) & 1) << 3;
          count += c && s.cgram[(word >> 10 & 7) * 16 + c];
        }
      }
      return count >= 8;
    };
    for (int y = 0; y + 1 < N; y++)
      for (int x = 0; x < N; x++)
        if (pit(x, y) && is_floor(x, y + 1) && !pit(x, y + 1) && drawn(x, y)) {
          const float h = north[(y + 1) * N + x];
          flat(x, y, [&](int) { return h; });
        }
    // A view into the depth is painted into some pits: walls and floors of a storey below, seen from above, far higher
    // than any wall. It is one picture: from its top edge to the ledge south of it, it lies on one even slope. With the
    // slope ending where an ordinary wall does, its straight lines would bend there.
    {
      std::vector<std::pair<int, int>> view(N, { -1, -1 });  // of each column: the top row and the ledge row
      for (int x = 0; x < N; x++)
        for (int y = N - 2; y >= 0; y--) {
          if (!pit(x, y) || pit(x, y + 1) || is_floor(x, y + 1) || !drawn(x, y)) continue;
          int top = y, foot = y + 1;
          while (pit(x, top - 1) && drawn(x, top - 1)) top--;
          while (foot < y + 5 && in(x, foot) && (attr_[cell(x, foot)] < 0x28 || attr_[cell(x, foot)] > 0x2f)) foot++;
          if (y - top < 5 || foot >= y + 5 || !in(x, foot)) continue;
          view[x] = { top, foot };
          break;
        }
      std::set<uint16_t> ways;  // the tiles of the floors at the upper level
      for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++)
          if (area[y * N + x] >= 0 && plan.drop[area[y * N + x]] == 0 && plan.kind[y * N + x] == RoomPlan::kFloor && !pit(x, y)) ways.insert(s.words[cell(x, y)]);
      for (int x = 0, n; x < N; x += n) {
        for (n = 1; x + n < N && view[x].second >= 0 && view[x + n].second == view[x].second;) n++;
        if (view[x].second < 0 || n < 4) continue;
        int top = view[x].first;
        for (int k = 1; k < n; k++) top = std::min(top, view[x + k].first);
        // Walkways painted into it, of the same tiles as the floor up here, are as high as that floor. Their walls go down
        // from them to all sides, one pixel for one, to the floor of the storey below.
        std::vector<std::pair<int, int>> walk;
        for (int cy = top; cy < view[x].second; cy++)
          for (int cx = x; cx < x + n; cx++)
            if (drawn(cx, cy) && ways.count(s.words[cell(cx, cy)])) walk.push_back({ cx, cy });
        if (walk.size() >= 16) {
          const float deep = -3.0f * kCell;  // as far down as the other floor of the room
          const int rim = view[x].second * per;
          for (int j = top * per; j < rim; j++)
            for (int i = x * per; i <= (x + n) * per; i++) {
              float h = deep;
              for (const auto &c : walk) {
                const int away = std::max({ c.first * per - i, i - (c.first + 1) * per, c.second * per - j, j - (c.second + 1) * per, 0 });
                h = std::max(h, -(float)(away * kStep));
              }
              high[j * G + i] = std::max(h, high[rim * G + i] - (rim - j) * kStep);
            }
          continue;
        }
        const int j0 = top * per, j1 = view[x].second * per;
        for (int i = x * per; i <= (x + n) * per; i++) {
          const float h0 = high[j0 * G + i], h1 = high[j1 * G + i];
          for (int j = j0 + 1; j < j1; j++) high[j * G + i] = h0 + (h1 - h0) * (j - j0) / (j1 - j0);
        }
      }
    }
    // The rails lie flat over the abyss, all of one net as high as the floor it starts from.
    {
      auto track = [&](int x, int y) { return in(x, y) && Track(attr_[cell(x, y)]); };
      std::vector<uint8_t> seen(N * N, 0);
      std::vector<std::pair<int, float>> set;  // grid points and their height
      for (int c = 0; c < N * N; c++) {
        if (seen[c] || !track(c % N, c / N)) continue;
        std::vector<int> net(1, c);
        std::map<float, int> found;  // the heights of the floor beside it
        seen[c] = 1;
        for (size_t q = 0; q < net.size(); q++)
          for (int k = 0; k < 4; k++) {
            const int x = net[q] % N + (k == 0) - (k == 1), y = net[q] / N + (k == 2) - (k == 3);
            if (track(x, y)) {
              if (!seen[y * N + x]) seen[y * N + x] = 1, net.push_back(y * N + x);
            } else if (in(x, y) && plan.kind[y * N + x] == RoomPlan::kFloor && !pit(x, y)) {
              found[north[y * N + x]]++;
            }
          }
        float h = 0;
        int most = 0;
        for (const auto &f : found)
          if (f.second > most) h = f.first, most = f.second;
        // Its drawing reaches a little into the abyss beside it.
        for (int t : net)
          for (int j = (t / N) * per - 2; j <= (t / N + 1) * per + 2; j++)
            for (int i = (t % N) * per - 2; i <= (t % N + 1) * per + 2; i++) {
              if (i < 0 || j < 0 || i >= G || j >= G) continue;
              const int x = std::min(i / per, N - 1), y = std::min(j / per, N - 1);
              if (track(x, y) || pit(x, y)) set.push_back({ j * G + i, h });
            }
      }
      for (const auto &p : set) high[p.first] = p.second;
    }
    // Under the bridge the game draws a lake, the camp above it and the top of a cliff below it. Camp and cliff
    // are one level, the water lies kDeep below, and between them stands one wall. It reaches from the edge of the
    // grass down to the water just as the one screen draws them. Those lines and the one where the water ends below
    // are noted here, x and y on the screen.
    if (s.camp) {
      static const int kBrink[][2] = { { 0, 44 }, { 20, 44 }, { 44, 69 }, { 60, 69 }, { 92, 101 }, { 156, 101 }, { 180, 85 }, { 192, 85 }, { 236, 42 }, { 256, 42 } };
      static const int kBehind[][2] = { { 0, 46 }, { 16, 46 }, { 40, 31 }, { 216, 31 }, { 240, 46 }, { 256, 46 } };  // the foot of the rock behind the camp
      auto line = [](const int (*p)[2], int x) {
        while (x > p[1][0]) p++;
        return p[0][1] + (p[1][1] - p[0][1]) * (float)(x - p[0][0]) / (p[1][0] - p[0][0]);
      };
      for (int i = 0; i < G; i++) {
        // The screen begins 128 pixels into the room. Beyond it the map is its mirror image.
        const int x = i * kStep, u = x - 128;
        const int on = u < 0 ? -u : u > 256 ? 512 - u : u;
        const float brink = 128 + line(kBrink, on), shore = 128 + kCampShore[on / 2];
        const float end = 128 + kCampBelow[on / 2];
        for (int j = 0; j < G; j++) {
          float &h = high[j * G + i];
          const int y = j * kStep;
          if (y >= end) h = 0;
          else if (y >= shore) h = (float)-kDeep;
          else if (y > brink) h = -kDeep * (y - brink) / (shore - brink);
          else h = 0;
          // Behind the camp the rock stands up as a wall as well.
          const float behind = 128 + line(kBehind, on);
          if (y < behind && y < brink) h = std::min(behind - y, 31.0f);
        }
      }
    }
    // The masonry at the sides of a bridge. It goes on over the walls below both its ends, which there have not yet risen
    // up to the way: ending with the floor below, it would leave a hole.
    std::vector<uint8_t> masonry(N * N, 0);  // the way from such a cell to the rail, 1 to 4
    for (int c = 0; c < N * N; c++) {
      if (!span[c] || plan.kind[c] != RoomPlan::kWall) continue;
      for (int k = 0; k < 4; k++) {
        const int x = c % N + (k == 0) - (k == 1), y = c / N + (k == 2) - (k == 3);
        if (in(x, y) && span[y * N + x] && plan.kind[y * N + x] != RoomPlan::kWall) masonry[c] = k + 1;
      }
    }
    for (int c = 0; c < N * N; c++) {
      if (!span[c] || !masonry[c]) continue;
      const int k = masonry[c] - 1, rx = (k == 0) - (k == 1), ry = (k == 2) - (k == 3);  // to the rail
      for (int way = -1; way <= 1; way += 2)  // along the bridge
        for (int n = 1; n < N; n++) {
          const int x = c % N + way * n * (ry != 0), y = c / N + way * n * (rx != 0), j = y * N + x;
          if (!in(x, y) || span[j] || plan.kind[j] != RoomPlan::kWall || attr_[cell(x, y)] != attr_[cell(c % N, c / N)]) break;
          if (!in(x + rx, y + ry) || north[(y + ry) * N + x + rx] != span_high[c]) break;
          masonry[j] = k + 1, span_high[j] = span_high[c];
        }
    }
    auto cell_at = cell;  // of the drawing, before the pieces below take the name
    std::vector<std::vector<Vertex>> cell(N * N);
    for (int y = 0; y < N; y++)
      for (int x = 0; x < N; x++) {
        if (plan.kind[y * N + x] == RoomPlan::kOut) continue;
        // A door is drawn deeper than the wall it is in, to hide whoever goes through. With no lid around it, that part
        // would stick out into the dark: there is no wall on either side of it.
        if (plan.kind[y * N + x] == RoomPlan::kDoor) {
          auto walled = [&](int dx, int dy) {  // one of both ways along this line ends at something that is drawn
            for (int d = -1; d <= 1; d += 2) {
              int tx = x, ty = y;
              while (in(tx, ty) && plan.kind[ty * N + tx] == RoomPlan::kDoor) tx += d * dx, ty += d * dy;
              if (!outside(tx, ty)) return true;
            }
            return false;
          };
          if (!walled(1, 0) || !walled(0, 1)) continue;
        }
        const bool below = plan.kind[y * N + x] == RoomPlan::kThing && is_in(x, y) && is_floor(x, y);  // there the floor is kept
        for (int sy = 0; sy < per; sy++)
          for (int sx = 0; sx < per; sx++) {
            const int i = x * per + sx, j = y * per + sy;
            auto corner = [&](int dx, int dy) {
              const float px = (i + dx) * (float)kStep, py = (j + dy) * (float)kStep;
              const float h = span[y * N + x] ? span_low[y * N + x] : high[(j + dy) * G + i + dx];  // below a bridge the lower floor goes on
              return point(px, h, py + h, px, py, 0, 1, 0);
            };
            Vertex q[4] = { corner(0, 0), corner(0, 1), corner(1, 1), corner(1, 0) };
            // The drawing shows the walls in the south from the front as well. Lying on it they lean outward.
            if (below) continue;
            // Cut along the more even diagonal: across the edge of a slanted wall it would come out in teeth.
            const int turned = std::fabs(q[1].y - q[3].y) < std::fabs(q[0].y - q[2].y);
            for (int t = 0; t < 2; t++) {
              Vertex tri[3] = { q[turned], q[turned + (t ? 2 : 1)], q[(turned + (t ? 3 : 2)) & 3] };
              const float h0 = tri[0].y, h1 = tri[1].y, h2 = tri[2].y;
              const float au = tri[1].u - tri[0].u, av = tri[1].v - tri[0].v, bu = tri[2].u - tri[0].u, bv = tri[2].v - tri[0].v, det = au * bv - bu * av;
              const float hx = ((h1 - h0) * bv - (h2 - h0) * av) / det, hy = (au * (h2 - h0) - bu * (h1 - h0)) / det;
              const float len = std::sqrt(hx * hx + (1 + hy) * (1 + hy) + hy * hy);
              // A sheer drop has nothing drawn on it, only the edge of the floor pulled down. It lies in shadow.
              const bool sheer = std::max({ h0, h1, h2 }) - std::min({ h0, h1, h2 }) >= 3 * kStep;
              for (Vertex &v : tri) {
                if (sheer) v.material = kMatSheer;
                if (len > 1e-3f) v.nx = -hx / len, v.ny = (1 + hy) / len, v.nz = -hy / len;
                cell[y * N + x].push_back(v);
              }
            }
          }
        const int c = y * N + x;
        const int side = masonry[c] - 1;  // of a cell of masonry: the way to the rail
        if (!span[c] && side < 0) continue;
        if (span[c]) {
          // The floor below is drawn elsewhere in the texture.
          const float du = (span_cell[c] % w_ - mx - x) * kCell, dv = (span_cell[c] / w_ - my - y) * kCell;
          const float su = span_cell[c] % w_ * kCell, sv = span_cell[c] / w_ * kCell;  // its place, behind the drawing of the map
          for (Vertex &v : cell[c]) v.u += du, v.v += dv, v.u0 = su, v.v0 = sv, v.u1 = su + kCell, v.v1 = sv + kCell;
        }
        // Its way and its rails are flat. The masonry at their sides goes down as far as the bridge is thick, one pixel for
        // one, and ends there.
        if (side < 0 && plan.kind[c] == RoomPlan::kWall) continue;
        auto top = [&](int dx, int dy) {
          const bool outer = side == 0 ? !dx : side == 1 ? dx : side == 2 ? !dy : side == 3 && dy;
          const float px = (x + dx) * kCell, py = (y + dy) * kCell, h = span_high[c] - (outer ? kCell : 0);
          return point(px, h, py + h, px, py, 0, 1, 0);
        };
        const Vertex deck[4] = { top(0, 0), top(0, 1), top(1, 1), top(1, 0) };
        for (int k : { 0, 1, 2, 0, 2, 3 }) cell[c].push_back(deck[k]);
        if (!span[c]) continue;
        // Where the way goes on over solid ground, what is below the bridge ends in a wall.
        for (int k = 0; k < 4; k++) {
          const int nx = x + (k == 0) - (k == 1), ny = y + (k == 2) - (k == 3);
          if (!in(nx, ny) || span[ny * N + nx] || plan.kind[c] == RoomPlan::kWall || north[ny * N + nx] != span_high[c]) continue;
          const float ax = (x + (k == 0)) * kCell, ay = (y + (k == 2)) * kCell, bx = ax + (k > 1 ? kCell : 0), by = ay + (k < 2 ? kCell : 0);
          auto end = [&](float px, float py, float h) {
            Vertex v = point(px, h, py + span_high[c], px, py, k == 1 ? 1.0f : k == 0 ? -1.0f : 0, 0, k == 3 ? 1.0f : k == 2 ? -1.0f : 0);
            v.material = kMatSheer;
            return v;
          };
          const Vertex q[4] = { end(ax, ay, span_high[c]), end(ax, ay, span_low[c]), end(bx, by, span_low[c]), end(bx, by, span_high[c]) };
          for (int e : { 0, 1, 2, 0, 2, 3 }) cell[c].push_back(q[e]);
        }
      }
    // Only what hangs together with a floor is drawn: a piece of wall on its own would float in the dark.
    std::vector<uint8_t> hangs(N * N, 0);
    std::vector<int> open;
    for (int c = 0; c < N * N; c++)
      if (is_floor(c % N, c / N)) hangs[c] = 1, open.push_back(c);
    while (!open.empty()) {
      const int c = open.back();
      open.pop_back();
      for (int k = 0; k < 4; k++) {
        const int x = c % N + (k == 0) - (k == 1), y = c / N + (k == 2) - (k == 3);
        if (in(x, y) && !hangs[y * N + x] && !cell[y * N + x].empty()) hangs[y * N + x] = 1, open.push_back(y * N + x);
      }
    }
    // The ceiling: all that no floor hangs together with, with the pattern that the game draws there. It lies on the same
    // height map and so goes on from the upper edges of the walls. Past the room it goes on as far as one can see, unless
    // another room is being shown beside it.
    std::vector<std::vector<Vertex>> ceiling(h_);
    if (around_ >= 0 && !open_sky_) {
      const float au = (around_ % w_) * kCell, av = (around_ / w_) * kCell;
      const int more = s.num_rooms == 1 ? 48 : 0;
      auto top = [&](int px, int py) { return high[std::min(std::max(py / kStep, 0), G - 1) * G + std::min(std::max(px / kStep, 0), G - 1)]; };
      for (int y = -more; y < N + more; y++)
        for (int x = -more; x < N + more; x++) {
          if (!s.camp && in(x, y) && hangs[y * N + x]) continue;  // under the bridge all of it is one sheet
          // As large pieces as the height map is even there.
          bool even = true;
          for (int j = 0; j <= per && even; j++)
            for (int i = 0; i <= per && even; i++) even = top((x * per + i) * kStep, (y * per + j) * kStep) == top(x * 8, y * 8);
          const int size = even ? 8 : kStep;
          std::vector<Vertex> &row = ceiling[std::min(std::max(y + my, 0), h_ - 1)];
          for (int py = 0; py < 8; py += size)
            for (int px = 0; px < 8; px += size) {
              auto at = [&](int dx, int dy) {
                const int X = x * 8 + px + dx, Y = y * 8 + py + dy;
                const float h = top(X, Y), u = au + ((x + mx) * 8 & 31) + px + dx, v = av + ((y + my) * 8 & 15) + py + dy;
                // Under the bridge there is no ceiling: every cell keeps its own drawing.
                if (s.camp) {
                  const float ou = (x + mx) * 8, ov = (y + my) * 8;
                  const float m = kind_[std::min(std::max(y + my, 0), h_ - 1) * w_ + std::min(std::max(x + mx, 0), w_ - 1)] == kWater ? kMatWater : kMatGround;
                  return Vertex{ x0_ + mx * kCell + X, h, y0_ + my * kCell + Y + h, ou + px + dx, ov + py + dy, 0, 1, 0, m, 0, ou, ov, ou + 8, ov + 8 };
                }
                return Vertex{ x0_ + mx * kCell + X, h, y0_ + my * kCell + Y + h, u, v, 0, 1, 0, kMatGround, 0, au, av, au + 32, av + 16 };
              };
              const Vertex q[4] = { at(0, 0), at(0, size), at(size, size), at(size, 0) };
              const int turned = std::fabs(q[1].y - q[3].y) < std::fabs(q[0].y - q[2].y);  // as on the walls
              if (s.camp && std::max({ q[0].y, q[1].y, q[2].y, q[3].y }) < 1 - kDeep) continue;  // the lake is laid further down
              for (int k : { 0, 1, 2, 0, 2, 3 }) row.push_back(q[(k + turned) & 3]);
            }
        }
    }
    // Pillars in a wall are flat in the height map, like the wall around them. Each bulges out of it into the room, its
    // drawing with it. They are found by the blocks the game builds them of.
    std::vector<std::vector<Vertex>> pillars(N);
    {
      static const float kBulge[9] = { 0, 3, 5, 6, 6, 6, 5, 3, 0 };  // across a pillar, every two pixels
      static const struct { int object, wide, tall, nx, nz; } kPillars[4] = {
        { 0x05, 2, 4, 0, 1 }, { 0x06, 2, 4, 0, -1 }, { 0x65, 4, 2, 1, 0 }, { 0x66, 4, 2, -1, 0 } };  // in the north, south, west, east
      for (const auto &p : kPillars) {
        const uint16_t *tiles = Dungeon_ObjectTiles(p.object);
        const bool upright = p.nx == 0;  // it runs from north to south in the drawing
        for (int y = 0; y + p.tall <= N; y++)
          for (int x = 0; x + p.wide <= N; x++) {
            int same = 0;
            for (int k = 0; k < 8; k++) {
              const int dx = upright ? k / 4 : k % 4, dy = upright ? k % 4 : k / 4;
              same += ((s.words[cell_at(x + dx, y + dy)] ^ tiles[k]) & ~0x2000) == 0;
            }
            if (same < 7) continue;  // one tile may be covered by something else
            auto at = [&](int across, int along) {  // across the pillar in steps of two pixels, along it too
              const int i = x * per + (upright ? across : along), j = y * per + (upright ? along : across);
              const float h = high[j * G + i], d = kBulge[across], px = i * (float)kStep, py = j * (float)kStep;
              // The upper end of the drawing is the top of the pillar: it lies flat, as high as the ceiling, and below
              // it the shaft goes down to the floor, in front of the wall.
              const int ends = 4 * per, cap = 8 / kStep;
              auto spot = [&](int s, int &si, int &sj) { si = x * per + (upright ? per : s), sj = y * per + (upright ? s : per); };
              int i0, j0, i1, j1;
              spot(0, i0, j0), spot(ends, i1, j1);
              const bool turned = high[j1 * G + i1] > high[j0 * G + i0];  // the top is at the far end
              const float top = turned ? high[j1 * G + i1] : high[j0 * G + i0];
              int foot = 0;
              for (int si, sj; foot < ends && (spot(turned ? ends - foot : foot, si, sj), high[sj * G + si] > 0); foot++) {}
              const int u = turned ? ends - along : along;
              if (top > 0 && foot > cap && u < foot) {
                const float f = u <= cap ? 0 : (u - cap) / (float)(foot - cap), out = u <= cap ? d * u / cap : d;
                const float at_along = turned ? ends - f * foot : f * foot, up = top * (1 - f);
                const float X = (x * per + (upright ? across : at_along)) * kStep, Y = (y * per + (upright ? at_along : across)) * kStep;
                return point(X + p.nx * out, up + 0.05f, Y + up + p.nz * out, px, py, 0, 1, 0);
              }
              return point(px + p.nx * d, h + 0.05f, py + h + p.nz * d, px, py, 0, 1, 0);
            };
            for (int along = 0; along < 4 * per; along++)
              for (int across = 0; across < 2 * per; across++) {
                const Vertex q[4] = { at(across, along), upright ? at(across, along + 1) : at(across + 1, along), at(across + 1, along + 1), upright ? at(across + 1, along) : at(across, along + 1) };
                for (int t = 0; t < 2; t++) {
                  Vertex tri[3] = { q[0], q[t + 1], q[t + 2] };
                  const float ax = tri[1].x - tri[0].x, ay = tri[1].y - tri[0].y, az = tri[1].z - tri[0].z;
                  const float bx = tri[2].x - tri[0].x, by = tri[2].y - tri[0].y, bz = tri[2].z - tri[0].z;
                  float nx = ay * bz - az * by, ny = az * bx - ax * bz, nz = ax * by - ay * bx;
                  const float len = std::sqrt(nx * nx + ny * ny + nz * nz);
                  if (len < 1e-3f) continue;
                  if (ny + nz * p.nz + nx * p.nx < 0) nx = -nx, ny = -ny, nz = -nz;  // towards the room
                  for (Vertex &v : tri) v.nx = nx / len, v.ny = ny / len, v.nz = nz / len, pillars[y].push_back(v);
                }
              }
          }
      }
    }
    // A canopy before the northern wall: a flat red roof in a golden frame and curtains that hang from its front edge.
    // The height map bent it into a ramp; here it stands as a tent of its own, and its cells are left out of the map.
    std::vector<std::vector<Vertex>> canopies(N);
    std::vector<uint8_t> covered(N * N, 0);
    for (int y = 0; y + 6 < N; y++)
      for (int x = 0; x + 1 < N; x++) {
        auto tile = [&](int cx, int cy) { return s.words[cell_at(cx, cy)] & 0x43ff; };
        if (tile(x, y) != 0x155 || tile(x + 1, y) != 0x151 || tile(x, y + 2) != 0x165) continue;
        int wide = 2;
        while (x + wide < N && tile(x + wide - 1, y) != 0x4155) wide++;
        if (x + wide > N || tile(x + wide - 1, y) != 0x4155) continue;
        for (int cy = y; cy < y + 6; cy++)
          for (int cx = x; cx < x + wide; cx++) covered[cy * N + cx] = 1;
        const float left = x * 8.0f, right = left + wide * 8, top = y * 8.0f, drop = 32;
        const float base = high[std::min((y + 6) * per, G - 1) * G + (x + wide / 2) * per];
        const float fore = top + 48 + base, aft = fore - 16;
        auto &out = canopies[y + 5];
        auto quad = [&](Vertex a, Vertex b, Vertex c, Vertex d) { out.insert(out.end(), { a, b, c, a, c, d }); };
        auto at = [&](float px, float h, float z, float pu, float pv, float nx, float ny, float nz) {
          Vertex q = point(px, base + h, z, pu, pv, nx, ny, nz);
          q.u0 = mx * 8 + left, q.v0 = my * 8 + top, q.u1 = mx * 8 + right, q.v1 = my * 8 + top + 48;
          return q;
        };
        // The roof, then the curtains in two halves of their height so that the golden rail stands out a little.
        quad(at(left, drop, aft, left, top + 0.1f, 0, 1, 0), at(left, drop, fore, left, top + 15.9f, 0, 1, 0), at(right, drop, fore, right, top + 15.9f, 0, 1, 0), at(right, drop, aft, right, top + 0.1f, 0, 1, 0));
        quad(at(left, drop, fore + 1.5f, left, top + 16, 0, 0, 1), at(left, drop - 6, fore + 1.5f, left, top + 22, 0, 0, 1), at(right, drop - 6, fore + 1.5f, right, top + 22, 0, 0, 1), at(right, drop, fore + 1.5f, right, top + 16, 0, 0, 1));
        quad(at(left, drop, fore, left, top + 16, 0, 1, 0), at(left, drop, fore + 1.5f, left, top + 17.5f, 0, 1, 0), at(right, drop, fore + 1.5f, right, top + 17.5f, 0, 1, 0), at(right, drop, fore, right, top + 16, 0, 1, 0));
        // Each drape of two cells bulges: folds catch the light.
        for (int k = 0; k < wide * 4; k++) {
          auto bulge = [&](int i) { return 2.2f * std::sin(3.14159265f * (i % 8) / 8.0f); };
          const float a = left + k * 2, b = a + 2, za = fore - 1.5f + bulge(k), zb = fore - 1.5f + bulge(k + 1);
          const float nx = za - zb, len = std::sqrt(nx * nx + 4);
          quad(at(a, drop - 6, za, a, top + 22, nx / len, 0, 2 / len), at(a, 0, za, a, top + 47.9f, nx / len, 0, 2 / len), at(b, 0, zb, b, top + 47.9f, nx / len, 0, 2 / len), at(b, drop - 6, zb, b, top + 22, nx / len, 0, 2 / len));
        }
        for (int side = -1; side <= 1; side += 2) {  // its sides, curtains too
          const float px = side < 0 ? left : right, pu = side < 0 ? left + 0.1f : right - 16, pw = pu + 15.9f;
          quad(at(px, drop, aft, pu, top + 16, side, 0, 0), at(px, 0, aft, pu, top + 47.9f, side, 0, 0), at(px, 0, fore, pw, top + 47.9f, side, 0, 0), at(px, drop, fore, pw, top + 16, side, 0, 0));
        }
        // The dark inside: its back and its floor.
        const float du = left + wide * 4 + 0.5f, dv = top + 46.5f;
        quad(at(left, drop, aft, du, dv, 0, 0, 1), at(left, 0, aft, du, dv, 0, 0, 1), at(right, 0, aft, du, dv, 0, 0, 1), at(right, drop, aft, du, dv, 0, 0, 1));
        quad(at(left, 0.1f, aft, du, dv, 0, 1, 0), at(left, 0.1f, fore - 1.5f, du, dv, 0, 1, 0), at(right, 0.1f, fore - 1.5f, du, dv, 0, 1, 0), at(right, 0.1f, aft, du, dv, 0, 1, 0));
      }
    // The forge of the smiths: a tub like the wooden one in the houses, full of embers, from front to back as the
    // hearth is drawn. Its wood is that of the water trough beside it. The wall behind goes on like next to it.
    std::vector<int> beside(N * N, -1);  // the column whose drawing a cell behind a forge takes
    int wood = -1;
    for (int i = 0; i < N * N && wood < 0; i++)
      if ((s.words[cell_at(i % N, i / N)] & 0xc3ff) == 0x1a0) wood = i;
    for (int y = 0; y + 8 <= N; y++)
      for (int x = 0; x + 8 <= N; x++) {
        auto tile = [&](int cx, int cy) { return s.words[cell_at(cx, cy)] & 0x43ff; };
        if (wood < 0 || tile(x, y) != 0x14a || tile(x + 5, y) != 0x414a || tile(x + 2, y + 2) != 0x1b3 || tile(x + 2, y + 3) != 0x1b4) continue;
        for (int cy = y; cy < y + 8; cy++)
          for (int cx = x; cx < x + 6; cx++) covered[cy * N + cx] = 1, beside[cy * N + cx] = x + 6 + ((cx - x) & 1);
        const float left = x * 8.0f + 12, top = y * 8.0f, high_up = 7, deep = 1.8f;
        const float base = high[std::min((y + 8) * per, G - 1) * G + (x + 3) * per];
        const float back = top + 32 + base, front = back + 32, l = 0.5f, w = 23.5f, a = 4.5f, b = 19.5f, c = back + 3.5f, d = front - 2.5f;
        const float wu = wood % N * 8.0f, wv = wood / N * 8.0f;
        auto &out = canopies[y + 7];
        auto quad = [&](Vertex p, Vertex q, Vertex r, Vertex t) { out.insert(out.end(), { p, q, r, p, r, t }); };
        // A point with the drawing at (pu, pv) of a block of du x dv pixels at (bu, bv).
        auto at = [&](float px, float h, float z, float bu, float bv, float du, float dv, float pu, float pv, float nx, float ny, float nz) {
          Vertex q = point(left + px, base + h, z, bu + pu, bv + pv, nx, ny, nz);
          q.u0 = mx * 8 + bu, q.v0 = my * 8 + bv, q.u1 = q.u0 + du, q.v1 = q.v0 + dv;
          return q;
        };
        auto timber = [&](float px, float h, float z, float pu, float pv, float nx, float ny, float nz) { return at(px, h, z, wu, wv, 48, 24, pu, pv, nx, ny, nz); };
        auto face = [&](float x0, float z0, float x1, float z1, float nx, float nz) {
          const float len = std::abs(x1 - x0) + std::abs(z1 - z0);
          quad(timber(x0, high_up, z0, 0.5f, 17.5f, nx, 0, nz), timber(x0, 0, z0, 0.5f, 23.9f, nx, 0, nz), timber(x1, 0, z1, len, 23.9f, nx, 0, nz), timber(x1, high_up, z1, len, 17.5f, nx, 0, nz));
        };
        face(l, front, w, front, 0, 1), face(l, back, w, back, 0, -1), face(l, back, l, front, -1, 0), face(w, front, w, back, 1, 0);
        // The rim: along it runs the top edge of the drawing.
        auto rim = [&](float x0, float z0, float x1, float z1) {
          const bool along = z1 - z0 > x1 - x0;
          const float len = along ? z1 - z0 : x1 - x0;
          quad(timber(x0, high_up, z0, 0.5f, 0.5f, 0, 1, 0), timber(x0, high_up, z1, along ? len : 0.5f, along ? 0.5f : 3.4f, 0, 1, 0), timber(x1, high_up, z1, along ? len : len, 3.4f, 0, 1, 0), timber(x1, high_up, z0, along ? 0.5f : len, along ? 3.4f : 0.5f, 0, 1, 0));
        };
        rim(l, back, w, c), rim(l, d, w, front), rim(l, c, a, d), rim(b, c, w, d);
        auto wall = [&](float x0, float z0, float x1, float z1, float nx, float nz) {
          quad(timber(x0, high_up, z0, 4.5f, 10, nx, 0, nz), timber(x0, high_up - deep, z0, 4.5f, 10, nx, 0, nz), timber(x1, high_up - deep, z1, 4.5f, 10, nx, 0, nz), timber(x1, high_up, z1, 4.5f, 10, nx, 0, nz));
        };
        wall(a, c, b, c, 0, 1), wall(a, c, a, d, 1, 0), wall(b, c, b, d, -1, 0), wall(a, d, b, d, 0, -1);
        // The embers, as the hearth shows them.
        auto ember = [&](float px, float z, float pu, float pv) { return at(px, high_up - deep, z, x * 8.0f, top, 48, 64, pu, pv, 0, 1, 0); };
        quad(ember(a, c, 16.5f, 17), ember(a, d, 16.5f, 47.5f), ember(b, d, 31.5f, 47.5f), ember(b, c, 31.5f, 17));
        fires_.push_back({ x0_ + mx * kCell + left + 12, base + high_up + 4, y0_ + my * kCell + back + 16, kBurns });
      }
    // Spikes in the floor stand up: a small point on each of the two that every tile of them shows.
    for (int y = 0; y < N; y++)
      for (int x = 0; x < N; x++) {
        if (attr_[cell_at(x, y)] != 0x0d || (s.words[cell_at(x, y)] & 0x3ff) != 0x1cc) continue;
        const float base = high[(y * per + per / 2) * G + x * per + per / 2];
        static const float kFoot[2][3] = { { 1.8f, 5.6f, 2.8f }, { 5.4f, 4.6f, 3.0f } };  // where each stands in its tile, and how high
        for (const auto &p : kFoot) {
          const float px = x * 8 + p[0], pz = y * 8 + p[1] + base, tall = p[2], r = 0.9f, u = x * 8 + p[0], v = y * 8 + p[1];
          auto at = [&](float dx, float h, float dz, float pu, float pv, float nx, float ny, float nz) {
            Vertex q = point(px + dx, base + h, pz + dz, pu, pv, nx, ny, nz);
            q.u0 = mx * 8 + x * 8, q.v0 = my * 8 + y * 8, q.u1 = q.u0 + 8, q.v1 = q.v0 + 8;
            return q;
          };
          for (int k = 0; k < 4; k++) {  // the sides: front, right, back, left
            static const float kAt[4][2] = { { -1, 1 }, { 1, 1 }, { 1, -1 }, { -1, -1 } };
            static const float kOut[4][2] = { { 0, 1 }, { 1, 0 }, { 0, -1 }, { -1, 0 } };
            const float tu = k == 1 || k == 2 ? u + 1 : u - 0.2f;  // the light side and the shaded one of the drawing
            canopies[y].push_back(at(0, tall, 0, tu, v - 3, kOut[k][0], 0.4f, kOut[k][1]));
            canopies[y].push_back(at(kAt[k][0] * r, 0, kAt[k][1] * r, tu, v - 0.5f, kOut[k][0], 0.4f, kOut[k][1]));
            canopies[y].push_back(at(kAt[(k + 1) & 3][0] * r, 0, kAt[(k + 1) & 3][1] * r, tu, v - 0.5f, kOut[k][0], 0.4f, kOut[k][1]));
          }
        }
      }
    const std::vector<Vertex> old(verts_);
    const std::vector<int> old_rows(row_start_[1]);
    verts_.clear();
    for (int row = 0; row < h_; row++) {
      row_start_[1][row] = (int)verts_.size();
      const int y = row - my;
      for (int k = old_rows[row]; k + 2 < old_rows[row + 1]; k += 3) {
        // The floor below things keeps its patched picture, all other ground and walls are replaced.
        const Vertex &a = old[k], &b = old[k + 1], &c = old[k + 2];
        const int cx = (int)std::floor((a.x + b.x + c.x) / 3 - x0_) / 8 - mx, cy = (int)std::floor((a.z + b.z + c.z - a.y - b.y - c.y) / 3 - y0_) / 8 - my;
        const bool below_thing = in(cx, cy) && !frame[cy * N + cx] && inside[cy * N + cx] && plan.kind[cy * N + cx] == RoomPlan::kThing && a.ny > 0.99f && b.ny > 0.99f && c.ny > 0.99f;
        const bool stairs = a.own > 0 && a.own < 2 * kStairsOwn;  // whole flights of steps, with their sides
        if (in(cx, cy) && covered[cy * N + cx] && a.material < 0.14f) continue;
        if (!s.camp && ((a.material >= 0.14f && a.material != kMatWater) || below_thing || stairs))  // water lies on the height map as well, see below
          for (int e = 0; e < 3; e++) {
            verts_.push_back(old[k + e]);
          }
      }
      verts_.insert(verts_.end(), ceiling[row].begin(), ceiling[row].end());
      if (y >= 0 && y < N) verts_.insert(verts_.end(), pillars[y].begin(), pillars[y].end());
      if (y >= 0 && y < N) verts_.insert(verts_.end(), canopies[y].begin(), canopies[y].end());
      if (y < 0 || y >= N) continue;
      for (int x = 0; x < N && !s.camp; x++)
        if (const int from = beside[y * N + x] >= 0 ? beside[y * N + x] : x; hangs[y * N + from] && (from != x || !covered[y * N + x]))
          for (Vertex v : cell[y * N + from]) {
            v.x += (x - from) * kCell;
            if (kind_[(y + my) * w_ + x + mx] == kWater && v.material == kMatGround) v.material = kMatWater;
            verts_.push_back(v);
          }
    }
    row_start_[1][h_] = (int)verts_.size();
    // What stands on the camp as a solid thing is painted over on the ground with what lies beside it.
    if (s.camp)
      for (size_t k = 0; k + 2 < verts_.size(); k += 3) {
        Vertex *t = &verts_[k];
        const float x = (t[0].x + t[1].x + t[2].x) / 3 - x0_ - mx * kCell - 128;
        const float y = (t[0].z + t[1].z + t[2].z - t[0].y - t[1].y - t[2].y) / 3 - y0_ - my * kCell - 128;
        float du = 0;
        if (y < 64 && x >= 48 && x < 80) du = 80;
        else if (y < 64 && x >= 176 && x < 208) du = -48;
        else if (y >= 64 && y < 80 && x >= 144 && x < 160) du = -16;
        else if (y >= 32 && y < 64 && x >= 96 && x < 128) du = 32;
        if (du) {
          for (int e = 0; e < 3; e++) t[e].u += du, t[e].u0 += du, t[e].u1 += du;
        }
      }
  }
  EmitThings(s, room, plan, area, inside, north);
  // The wall angle in the settings. Upwards, all that stands closes in towards the middle of the floor or opens away
  // from it. Closing, only the walls at the sides move, and never past upright: a wall that hangs over, or a steeper one
  // in front, could not be seen. Each height moves as one, so nothing can cross.
  if (g_hd2d_prefs.wall_steep && mid_x > 0 && lid_h_ > 0) {
    const float steep = 0.05f * g_hd2d_prefs.wall_steep, most = 0.85f * lid_h_;
    const float cx = x0_ + mx * kCell + mid_x, cz = y0_ + my * kCell + mid_z;
    auto by_x = [&](float x, float h) {
      const float up = std::min(std::max(h / lid_h_, 0.0f), 1.0f), d = -steep * (x - cx);
      return (steep > 0 ? std::min(std::max(d, -most), most) : d) * up;
    };
    auto by_z = [&](float z, float h) { return steep > 0 ? 0 : -steep * (z - cz) * std::min(std::max(h / lid_h_, 0.0f), 1.0f); };
    // Things keep their shape: each moves as a whole, as far as the wall does where its foot is. What stands on the
    // floor stays. Parts that lie over one another, as a flame over its bowl, are one thing.
    struct Body { float x0, x1, z0, z1, low, dx, dz; };
    std::vector<Body> bodies;
    auto thing = [](const Vertex &v) { return v.material >= kMatObject && v.material < kMatSprite; };
    std::vector<int> of(verts_.size() - first_vert, -1);
    auto touch = [](const Body &a, const Body &b) { return a.x0 <= b.x1 + 1 && b.x0 <= a.x1 + 1 && a.z0 <= b.z1 + 1 && b.z0 <= a.z1 + 1; };
    std::vector<int> into;  // the body a body has become a part of
    auto root = [&](int i) { while (into[i] != i) i = into[i] = into[into[i]]; return i; };
    for (size_t t = first_vert; t + 2 < verts_.size(); t += 3) {
      const Vertex *v = &verts_[t];
      if (!thing(v[0])) continue;
      Body n = { std::min({ v[0].x, v[1].x, v[2].x }), std::max({ v[0].x, v[1].x, v[2].x }), std::min({ v[0].z, v[1].z, v[2].z }), std::max({ v[0].z, v[1].z, v[2].z }), std::min({ v[0].y, v[1].y, v[2].y }), 0, 0 };
      int at = -1;
      for (int i = 0; i < (int)bodies.size(); i++) {
        if (into[i] != i || !touch(bodies[i], n)) continue;
        Body &m = bodies[i];
        n = { std::min(n.x0, m.x0), std::max(n.x1, m.x1), std::min(n.z0, m.z0), std::max(n.z1, m.z1), std::min(n.low, m.low), 0, 0 };
        if (at < 0) at = i;
        else into[i] = at;
      }
      if (at < 0) at = (int)bodies.size(), bodies.push_back(n), into.push_back(at);
      else bodies[at] = n;
      for (int k = 0; k < 3; k++) of[t - first_vert + k] = at;
    }
    for (Body &b : bodies) b.dx = by_x((b.x0 + b.x1) / 2, b.low), b.dz = by_z((b.z0 + b.z1) / 2, b.low);
    for (size_t i = first_fire; i < fires_.size(); i++) {  // their light goes along
      Terrain::Fire &f = fires_[i];
      float dx = by_x(f.x, f.high), dz = by_z(f.z, f.high);
      for (int k = 0; k < (int)bodies.size(); k++) {
        const Body &b = bodies[k];
        if (into[k] == k && f.x >= b.x0 - 2 && f.x <= b.x1 + 2 && f.z >= b.z0 - 2 && f.z <= b.z1 + 2) dx = b.dx, dz = b.dz;
      }
      f.x += dx, f.z += dz;
    }
    for (size_t t = first_vert; t < verts_.size(); t++) {
      Vertex &v = verts_[t];
      if (thing(v)) {
        const int i = of[t - first_vert];
        if (i >= 0) v.x += bodies[root(i)].dx, v.z += bodies[root(i)].dz;
      } else if (v.material < 0.2f) {
        const float dx = by_x(v.x, v.y), dz = by_z(v.z, v.y);
        v.x += dx, v.z += dz;
      }
    }
  }
}

// The balcony of Agahnim: two rails on nine posts, and the sky behind them. All of it is drawn from the front in the
// north: 24 pixels high, the upper rail, a gap, the lower one; and a post, two cells wide, with its foot on the floor.
void Terrain::EmitBalcony(const Hd2dScene &s, const Hd2dRoom &room, int row) {
  const float X = x0_ + room.x * kCell, Z = y0_ + room.y * kCell;
  const float pu = (9 + room.x) * kCell, ru = (11 + room.x) * kCell, v = (36 + room.y) * kCell;
  auto rail = [&](float ax, float az, float bx, float bz, float low, float high, float v0, float v1, float ma, float mb) {  // along the edge of the floor, which is to its right
    const float len = std::hypot(bx - ax, bz - az), nx = -(bz - az) / len, nz = (bx - ax) / len;  // towards the floor
    auto at = [&](bool end, float out, float h, float tv, float px, float py, float pz) {
      const float more = end ? mb * out : -ma * out;  // so that both rails meet at a bend
      return Vertex{ X + (end ? bx : ax) - nx * out + nz * more, h, Z + (end ? bz : az) - nz * out - nx * more, ru + 4.5f, v + tv, px, py, pz, kMatGround, 0, ru, v, ru + 8, v + 24 };
    };
    const float in = 0, out = 5, light = v0 + 0.5f;
    Quad(at(false, in, high, v0, nx, 0, nz), at(false, in, low, v1, nx, 0, nz), at(true, in, low, v1, nx, 0, nz), at(true, in, high, v0, nx, 0, nz));
    Quad(at(false, out, high, v0, -nx, 0, -nz), at(false, out, low, v1, -nx, 0, -nz), at(true, out, low, v1, -nx, 0, -nz), at(true, out, high, v0, -nx, 0, -nz));
    Quad(at(false, out, high, light, 0, 1, 0), at(false, in, high, light, 0, 1, 0), at(true, in, high, light, 0, 1, 0), at(true, out, high, light, 0, 1, 0));
  };
  auto post = [&](float cx, float cz) {  // eight sides, all show the middle of the drawing
    auto at = [&](float px, float h, float pz, float tu, float tv, float nx, float ny, float nz) { return Vertex{ X + cx + px, h, Z + cz + pz, pu + tu, v + tv, nx, ny, nz, kMatObject, 0, pu, v, pu + 16, v + 32 }; };
    auto ring = [&](float r0, float h0, float v0, float r1, float h1, float v1) {
      for (int k = 0; k < 8; k++) {
        const float a = (k - 0.5f) * 0.785398f, b = (k + 0.5f) * 0.785398f, m = k * 0.785398f, w = 0.3827f;
        Quad(at(std::sin(a) * r1, h1, std::cos(a) * r1, 8 - w * r1, v1, std::sin(m), 0, std::cos(m)), at(std::sin(a) * r0, h0, std::cos(a) * r0, 8 - w * r0, v0, std::sin(m), 0, std::cos(m)),
             at(std::sin(b) * r0, h0, std::cos(b) * r0, 8 + w * r0, v0, std::sin(m), 0, std::cos(m)), at(std::sin(b) * r1, h1, std::cos(b) * r1, 8 + w * r1, v1, std::sin(m), 0, std::cos(m)));
      }
    };
    auto lid = [&](float r, float h, float tu, float tv) {
      for (int k = 0; k < 8; k++) {
        const float a = (k - 0.5f) * 0.785398f, b = (k + 0.5f) * 0.785398f;
        Vertex q[3] = { at(0, h, 0, tu, tv, 0, 1, 0), at(std::sin(a) * r, h, std::cos(a) * r, tu, tv, 0, 1, 0), at(std::sin(b) * r, h, std::cos(b) * r, tu, tv, 0, 1, 0) };
        verts_.insert(verts_.end(), q, q + 3);
      }
    };
    ring(7, 0, 27.9f, 7, 3, 25), ring(8, 3, 25, 8, 5, 23), ring(8, 5, 23, 6.6f, 7, 21), ring(6.6f, 7, 21, 6.6f, 16, 13), ring(6.6f, 16, 13, 8, 21, 7.5f), ring(8, 21, 7.5f, 8, 25, 5.5f);
    lid(8, 25, 1.5f, 3.5f), lid(5, 25.05f, 8.5f, 2.5f);
  };
  auto rails = [&](float ax, float az, float bx, float bz, float ma, float mb) { rail(ax, az, bx, bz, 17, 24, 1, 8, ma, mb), rail(ax, az, bx, bz, 0, 8, 16, 24, ma, mb); };
  const float turn = 0.4142f;
  const float west = 40, east = 216, north = 312, bend = 344, end = 456;  // the edges of the floor
  if (row == 43) {
    rails(west + 32, north, east - 32, north, turn, turn), rails(west, bend, west + 32, north, turn, turn), rails(east - 32, north, east, bend, turn, turn);
    rails(west, end, west, bend, 0, turn), rails(east, bend, east, end, turn, 0);
    for (float x : { 80.0f, 128.0f, 176.0f }) post(x, north - 4);
  }
  for (float z : { 352.0f, 400.0f, 448.0f })
    if (row * kCell == z) post(west - 4, z), post(east + 4, z);
}

// The things of the camp under the bridge, solid: the two piers, the wood of the fire and the landing at the foot of
// the ladder. X, Z: where the screen begins in the world, U, V: in the map. Each wears its own drawing.
void Terrain::EmitCamp(float X, float Z, float U, float V, float deep) {
  struct P { float x, h, z, u, v; };
  auto quad = [&](P a, P b, P c, P d, float u0, float v0, float u1, float v1) {
    const float ax = b.x - a.x, ay = b.h - a.h, az = b.z - a.z, bx = c.x - a.x, by = c.h - a.h, bz = c.z - a.z;
    float nx = ay * bz - az * by, ny = az * bx - ax * bz, nz = ax * by - ay * bx;
    const float len = std::max(std::sqrt(nx * nx + ny * ny + nz * nz), 1e-3f);
    if (ny + nz < 0) nx = -nx, ny = -ny, nz = -nz;  // towards the camera
    for (const P &p : { a, b, c, a, c, d })
      verts_.push_back(Vertex{ X + p.x, p.h, Z + p.z, U + p.u, V + p.v, nx / len, ny / len, nz / len, kMatObject, 0, U + u0, V + v0, U + u1, V + v1 });
  };
  // The piers: round, one ring of the drawing above the other, as far up as one sees.
  for (float px : { 64.0f, 192.0f })
    for (int ring = 0; ring < 6; ring++)
      for (int k = 0; k < 20; k++) {
        const float a = k * 0.3141593f, b = (k + 1) * 0.3141593f, low = ring * 16.0f, up = low + 16, vl = ring ? 47.0f : 58.0f, vu = vl - 15;
        const float sa = std::sin(a), ca = std::cos(a), sb = std::sin(b), cb = std::cos(b);
        auto at = [&](float sn, float cs, float h, float v) { return P{ px + 16 * sn, h, 46 + 16 * cs, px + 15.8f * sn, v }; };
        quad(at(sa, ca, up, vu), at(sa, ca, low, vl), at(sb, cb, low, vl), at(sb, cb, up, vu), px - 16, 0, px + 16, 64);
      }
  // The tent: its front as it is drawn, and two slopes of cloth back from it.
  {
    const float front = 60, back = 42, high = 24;
    quad({ 97, 0, front, 97, 63 }, { 112, high, front, 112, 33 }, { 127, 0, front, 127, 63 }, { 112, 0, front, 112, 63 }, 96, 32, 128, 64);
    for (float side : { 97.0f, 127.0f }) {
      const float inner = side < 112 ? 108.0f : 116.0f;
      quad({ side, 0, back, side, 60 }, { side, 0, front, side + (inner - side) / 3, 62 }, { 112, high, front, inner, 46 }, { 112, high, back, inner, 40 }, 96, 36, 128, 64);
    }
    quad({ 97, 0, back, 100, 56 }, { 112, high, back, 112, 40 }, { 127, 0, back, 124, 56 }, { 112, 0, back, 112, 56 }, 96, 32, 128, 64);
  }
  // The wood of the fire: logs that lean together.
  for (int log = 0; log < 6; log++) {
    const float a = log * 1.0471976f + 0.3f, dx = std::sin(a), dz = std::cos(a), sx = dz * 2, sz = -dx * 2;
    const float fx = 152 + dx * 8, fz = 74 + dz * 6, tx = 152 - dx * 1.5f, tz = 74 - dz * 1.5f;
    auto at = [&](bool top, float side, float h, float tu, float tv) { return P{ (top ? tx : fx) + sx * side, (top ? 7.0f : 0.3f) + h, (top ? tz : fz) + sz * side, tu, tv }; };
    const float u0 = 146, v0 = 69, u1 = 158, v1 = 77;
    quad(at(false, -1, 1, u0, v0), at(false, 0, 3, u0, v0 + 2), at(true, 0, 3, u1, v0 + 2), at(true, -1, 1, u1, v0), u0, v0, u1, v1);
    quad(at(false, 0, 3, u0, v0 + 2), at(false, 1, 1, u0, v0 + 4), at(true, 1, 1, u1, v0 + 4), at(true, 0, 3, u1, v0 + 2), u0, v0, u1, v1);
    quad(at(false, -1, 1, u0, v1 - 2), at(false, 0, 3, u0, v1), at(false, 1, 1, u0, v1 - 2), at(false, 0, 0, u0, v1), u0, v0, u1, v1);
  }
  // A box with its drawing on the top and, from the rows below `front`, on the sides.
  auto box = [&](float x0, float x1, float h0, float h1, float z0, float z1, float v0, float v1, float front0, float front1) {
    quad({ x0, h1, z0, x0, v0 }, { x0, h1, z1, x0, v1 }, { x1, h1, z1, x1, v1 }, { x1, h1, z0, x1, v0 }, x0, v0, x1, v1);
    quad({ x0, h1, z1, x0, front0 }, { x0, h0, z1, x0, front1 }, { x1, h0, z1, x1, front1 }, { x1, h1, z1, x1, front0 }, x0, front0, x1, front1);
    for (float x : { x0, x1 }) quad({ x, h1, z0, x0, front0 }, { x, h0, z0, x0, front1 }, { x, h0, z1, x0 + 3, front1 }, { x, h1, z1, x0 + 3, front0 }, x0, front0, x1, front1);
  };
  auto wall = [&](float h) { return 101 + 47 * (-h / deep) + h; };  // how far south the wall under the camp is at a height
  // The ladder goes on down to the water, rung after rung, like the ladders up the cliffs out in the world.
  for (float y = 101; y < 148; y += 8) {
    const float end = std::min(y + 8, 148.0f), h0 = -deep * (y - 101) / 47, h1 = -deep * (end - 101) / 47, v = 112 + (end - y);
    quad({ 112, h0, y + h0 + 1, 112, 112 }, { 112, h1, end + h1 + 1, 112, v }, { 144, h1, end + h1 + 1, 144, v }, { 144, h0, y + h0 + 1, 144, 112 }, 112, 112, 144, 120);
  }
  // The landing, built like those at the ladders out in the world: a flat slab on the water with the whole drawing
  // on its top and the last rows of it on its sides.
  const float z0 = wall(-deep) - 2;
  box(112, 144, -deep - 2, -deep + 8, z0, z0 + 19, 128, 147, 147, 152);
}

// A square stone: only its flat top with the edge that slopes down to the floor on all sides, as it is drawn.
void AppendBlock(std::vector<Vertex> &out, float X, float Z, float level, float u, float v, float material) {
  const float size = 16, edge = 4, high = 3.5f;
  auto at = [&](float x, float h, float z, float nx, float ny, float nz) {
    return Vertex{ X + x, level + h, Z + z, u + x, v + z, nx, ny, nz, material, 0, u, v, u + size, v + size };
  };
  auto quad = [&](const Vertex &a, const Vertex &b, const Vertex &c, const Vertex &d) { out.insert(out.end(), { a, b, c, a, c, d }); };
  const float in = edge, far = size - edge, a = 0.6f, b = 0.8f;
  quad(at(in, high, in, 0, 1, 0), at(in, high, far, 0, 1, 0), at(far, high, far, 0, 1, 0), at(far, high, in, 0, 1, 0));
  quad(at(0, 0, 0, 0, b, -a), at(in, high, in, 0, b, -a), at(far, high, in, 0, b, -a), at(size, 0, 0, 0, b, -a));
  quad(at(in, high, far, 0, b, a), at(0, 0, size, 0, b, a), at(size, 0, size, 0, b, a), at(far, high, far, 0, b, a));
  quad(at(0, 0, 0, -a, b, 0), at(0, 0, size, -a, b, 0), at(in, high, far, -a, b, 0), at(in, high, in, -a, b, 0));
  quad(at(far, high, in, a, b, 0), at(far, high, far, a, b, 0), at(size, 0, size, a, b, 0), at(size, 0, 0, a, b, 0));
}

// The altar of the chapel, 32 x 32 pixels: eight rows show its top, the others its front. Its foot, from the bright
// ledge on, and the crest with the jewel stand out a little.
void AppendAltar(std::vector<Vertex> &out, float X, float Z, float level, float u, float v, float material) {
  const float size = 32, top = 8, ledge = 24, tall = size - top, foot = size - ledge, out_foot = 3, out_crest = 1.5f, c0 = 13, c1 = 19;
  auto at = [&](float x, float h, float z, float px, float py, float nx, float ny, float nz) {
    return Vertex{ X + x, level + h, Z + z, u + px, v + py, nx, ny, nz, material, 0, u, v, u + size, v + size };
  };
  auto quad = [&](const Vertex &a, const Vertex &b, const Vertex &c, const Vertex &d) { out.insert(out.end(), { a, b, c, a, c, d }); };
  auto front = [&](float x0, float x1, float h0, float h1, float z) {
    quad(at(x0, h1, z, x0, size - h1, 0, 0.3f, 1), at(x0, h0, z, x0, size - h0, 0, 0.3f, 1), at(x1, h0, z, x1, size - h0, 0, 0.3f, 1), at(x1, h1, z, x1, size - h1, 0, 0.3f, 1));
  };
  auto flat = [&](float x0, float x1, float h, float z0, float z1, float p0, float p1) {
    quad(at(x0, h, z0, x0, p0, 0, 1, 0), at(x0, h, z1, x0, p1, 0, 1, 0), at(x1, h, z1, x1, p1, 0, 1, 0), at(x1, h, z0, x1, p0, 0, 1, 0));
  };
  auto side = [&](float x, bool east, float h0, float h1, float z0, float z1, float p) {  // p: the column whose edges run on around the corner
    const float n = east ? 1 : -1, back = p;
    quad(at(x, h1, z0, back, size - h1, n, 0.2f, 0), at(x, h0, z0, back, size - h0, n, 0.2f, 0), at(x, h0, z1, p, size - h0, n, 0.2f, 0), at(x, h1, z1, p, size - h1, n, 0.2f, 0));
  };
  const float back = -out_foot - top, body = -out_foot;
  flat(0, size, tall, back, body, 0, top);
  front(0, size, foot, tall, body);
  front(0, size, 0, foot, 0);
  flat(0, size, foot, body, 0, ledge, ledge + 2);
  front(c0, c1, foot, tall, body + out_crest);
  flat(c0, c1, tall, body, body + out_crest, top - 1, top);
  for (int k = 0; k < 2; k++) {
    side(k ? size : 0, k, foot, tall, back, body, k ? size - 3.5f : 3.5f);
    side(k ? size : 0, k, 0, foot, back, 0, k ? size - 3.5f : 3.5f);
    side(k ? c1 : c0, k, foot, tall, body, body + out_crest, k ? c1 - 0.5f : c0 + 0.5f);
  }
}

// The hanging with the crossed swords, 48 x 32 pixels: a flat slab against the wall. Its two posts stand out a
// little, and the bar at its foot still more.
void AppendMantle(std::vector<Vertex> &out, float X, float Z, float level, float u, float v, float material) {
  const float wide = 48, tall = 32, thick = 6;
  auto at = [&](float x, float h, float z, float px, float py, float nx, float ny, float nz) {
    return Vertex{ X + x, level + h, Z + z, u + px, v + py, nx, ny, nz, material, 0, u, v, u + wide, v + tall };
  };
  auto quad = [&](const Vertex &a, const Vertex &b, const Vertex &c, const Vertex &d) { out.insert(out.end(), { a, b, c, a, c, d }); };
  // The columns x0..x1 and the rows below h1 down to h0, standing out to z from the wall at -thick.
  auto box = [&](float x0, float x1, float h0, float h1, float z) {
    const float top = tall - h1, foot = tall - h0;
    quad(at(x0, h1, z, x0, top, 0, 0.3f, 1), at(x0, h0, z, x0, foot, 0, 0.3f, 1), at(x1, h0, z, x1, foot, 0, 0.3f, 1), at(x1, h1, z, x1, top, 0, 0.3f, 1));
    quad(at(x0, h1, -thick, x0, top + 1, 0, 1, 0), at(x0, h1, z, x0, top + 3, 0, 1, 0), at(x1, h1, z, x1, top + 3, 0, 1, 0), at(x1, h1, -thick, x1, top + 1, 0, 1, 0));
    for (int k = 0; k < 2; k++) {
      const float x = k ? x1 : x0, p = k ? x1 - 2.5f : x0 + 2.5f, n = k ? 1 : -1;
      quad(at(x, h1, -thick, p, top, n, 0.2f, 0), at(x, h0, -thick, p, foot, n, 0.2f, 0), at(x, h0, z, p, foot, n, 0.2f, 0), at(x, h1, z, p, top, n, 0.2f, 0));
    }
  };
  box(0, wide, 0, tall, 0);
  box(2, 10, 0, tall - 2, 2);
  box(wide - 10, wide - 2, 0, tall - 2, 2);
  box(10, wide - 10, 2, 8, 3.5f);
}

// The bars in front of a cell: they stand on its two low walls and reach up to a beam at the height of the walls.
// Between them is the door. x: left end of the beam in the drawing. Their drawing lies in the margin, see CaptureRoom.
void Terrain::EmitBars(float x, float z, float level) {
  const float H = std::min(lid_h_, 20.0f), foot = 4, deep = 2, a = x + 24, b = x + 104, gap0 = x + 56, gap1 = x + 72;
  auto box = [&](float x0, float x1, float in, float z0, float z1, float h0, float h1, float u, float v, float du, float dv, float top_v) {  // in: how much shorter its lower edge is at the two ends of the opening
    const float cu = std::floor(u / 8) * 8, cv = std::floor(v / 8) * 8;
    auto at = [&](float px, float h, float pz, float tu, float tv, float nx, float ny, float nz) { return Vertex{ px, level + h, pz + level, tu, tv, nx, ny, nz, kMatObject, 0, cu, cv, cu + 8, cv + 8 }; };
    const float l = x0 == a ? in : 0, r = x1 == b ? in : 0;
    for (float p = x0; p < x1; p += 8) {  // the drawing repeats after a cell
      const float q = std::min(p + 8, x1), u1 = u + (du ? du : q - p), p1 = p == x0 ? p - l : p, q1 = q == x1 ? q + r : q;
      Quad(at(p1, h1, z1, u, v, 0, 0, 1), at(p, h0, z1, u, v + dv, 0, 0, 1), at(q, h0, z1, u1, v + dv, 0, 0, 1), at(q1, h1, z1, u1, v, 0, 0, 1));
      Quad(at(p1, h1, z0, u, top_v, 0, 1, 0), at(p1, h1, z1, u, top_v, 0, 1, 0), at(q1, h1, z1, u1, top_v, 0, 1, 0), at(q1, h1, z0, u1, top_v, 0, 1, 0));
      Quad(at(q1, h1, z0, u1, v, 0, 0, -1), at(q, h0, z0, u1, v + dv, 0, 0, -1), at(p, h0, z0, u, v + dv, 0, 0, -1), at(p1, h1, z0, u, v, 0, 0, -1));
    }
    for (int side = -1; side <= 1; side += 2) {
      const float px = side < 0 ? x0 : x1, tu = side < 0 ? u + 0.5f : u + (du ? du : 8) - 0.5f;
      Quad(at(px, h1, z1, tu, v, side, 0, 0), at(px, h0, z1, tu, v + dv, side, 0, 0), at(px, h0, z0, tu, v + dv, side, 0, 0), at(px, h1, z0, tu, v, side, 0, 0));
    }
  };
  const float lean = kLeanOut, mid = H * 0.5f;
  for (int k = 0; k < 4; k++)
    for (int side = 0; side < 2; side++) {
      const float px = side ? gap1 + k * 8 : a + k * 8 + 5;
      for (float h = foot; h < H - 4; h += 6) box(px, px + 3, 0, z - deep / 2, z + deep / 2, h, std::min(h + 6, H - 4), 77, 1, 3, std::min(6.0f, H - 4 - h), 3.5f);
    }
  for (int side = 0; side < 2; side++)  // the beam at half their height ends at the door
    box(side ? gap1 : a, side ? b : gap0, 0, z - 2, z + 2, mid - 2, mid + 3, 72, 8, 0, 5, 8.5f);
  box(a - lean * (H - 4), b + lean * (H - 4), 0, z - 2.5f, z + 2.5f, H - 4, H + 0.3f, 64, 4, 0, 4, 1.5f);
}

// Furniture, pots, chests, statues: what stands on the floor. Its drawing shows the top and below it the front.
void Terrain::EmitThings(const Hd2dScene &s, const Hd2dRoom &room, const RoomPlan &plan, const std::vector<int> &area, const std::vector<int> &inside, const std::vector<float> &level) {
  const int mx = room.x, my = room.y, N = RoomPlan::kN;
  auto cell = [&](int x, int y) { return (y + my) * w_ + x + mx; };
  auto pixel = [&](int word, int px, int py) {  // colour number of a pixel of a tile, 0: transparent
    const int row = word & 0x8000 ? 7 - py : py, k = word & 0x4000 ? px : 7 - px, at = s.bg_tile_addr + (word & 0x3ff) * 16 + row;
    const int low = s.vram[at & 0x7fff] >> k, high = s.vram[(at + 8) & 0x7fff] >> k;
    const int c = (low & 1) | (low >> 8 & 1) << 1 | (high & 1) << 2 | (high >> 8 & 1) << 3;
    return c ? (word >> 10 & 7) * 16 + c : 0;
  };
  struct Item { int x0, y0, x1, y1; std::vector<int> cells; int form, like, from; };  // form: a piece of furniture; like, from: row and column of its drawing
  std::vector<Item> items;
  std::vector<uint8_t> seen(N * N, 0);
  // Barrels, stools, tables and beds. Where barrels stand behind each other the lower part is only drawn at the last one.
  // Under the bridge there is no furniture: its shores are drawn with tiles that are torches in the dungeons.
  auto word = [&](int x, int y) { return !s.camp && x >= 0 && y >= 0 && x < N && y < N ? s.words[cell(x, y)] & 0xc3ff : -1; };
  auto put = [&](int x, int y, int w, int h, int form, int like, int from) {
    items.push_back({ x, y, x + w, y + h, {}, form, like, from });
    for (int k = 0; k < w * h; k++) seen[(y + k / w) * N + x + k % w] = 1;
  };
  for (int i = 0; i + N < N * N; i++) {  // lamps in the walls at the sides
    const int x = i % N, y = i / N;
    for (int side = 0; side < 2; side++) {  // 0: in the western wall
      const int flip = side ? 0x4000 : 0, floor = side ? x - 1 : x + 1;
      if (word(x, y) != (0x103 | flip) || word(x, y + 1) != (0x8103 | flip) || word(side ? x + 1 : x - 1, y) != (0x1c7 | flip) || floor < 0 || floor >= N) continue;
      const float g = level[y * N + floor];
      fires_.push_back({ (float)x0_ + (floor + mx) * kCell + 4, g + 14, (float)y0_ + (y + 1 + my) * kCell + g, kBurns });
    }
  }
  for (int i = 0; i + N + 1 < N * N; i++) {  // and the two flames in the northern and southern walls
    const int x = i % N, y = i / N;
    const bool north = word(x, y) == 0x1c6 && word(x + 1, y) == 0x41c6 && word(x, y + 1) == 0x102, south = word(x, y) == 0x8102 && word(x + 1, y) == 0xc102 && word(x, y + 1) == 0x81c6;
    if (!north && !south) continue;
    int to = north ? y + 2 : y - 1;
    while (to > 0 && to < N - 1 && std::abs(to - y) < 6 && !inside[to * N + x]) to += north ? 1 : -1;
    if (!inside[to * N + x]) continue;
    const float g = level[to * N + x];
    fires_.push_back({ (float)x0_ + (x + 1 + mx) * kCell, g + 15, (float)y0_ + (to + my) * kCell + (north ? 12 : 4) + g, kBurns });
  }
  for (int i = 0; i < N * N; i++) {  // water that falls out of the mouth of a face in the wall
    const int x = i % N, y = i / N;
    if (word(x, y) != 0x180 || word(x, y + 2) != 0x1a0 || (word(x + 1, y + 2) & 0x3ff) != 0x1b2 || y + 3 >= N || !inside[i + 3 * N + 1]) continue;
    const float g = level[i + 3 * N + 1], wall = (y + 3 + my) * kCell, u = (x + 1 + mx) * kCell, v = (y + 2 + my) * kCell;
    const float way[4][2] = { { 0.2f, 7.5f }, { 4.5f, 6.5f }, { 8.0f, 3.8f }, { 10.0f, 0.2f } };  // away from the wall, height
    const float down[4] = { 0, 4.5f, 8, 12 };
    for (int k = 0; k < 3; k++) {
      const float a = down[k] >= 8 ? down[k] - 4.5f : down[k], b = down[k] >= 8 ? down[k + 1] - 4.5f : down[k + 1];
      const float dz = way[k + 1][0] - way[k][0], dh = way[k][1] - way[k + 1][1], len = std::hypot(dz, dh);
      auto at = [&](float px, int e, float pv) { return Vertex{ x0_ + u + px, g + way[e][1], y0_ + wall + way[e][0] + g, u + px, v + pv, 0, dz / len, dh / len, 0, 0, u, v, u + 16, v + 8 }; };
      const Vertex q[4] = { at(0, k, a), at(0, k + 1, b), at(16, k + 1, b), at(16, k, a) };
      for (int c : { 0, 1, 2, 0, 2, 3 }) verts_.push_back(q[c]);
    }
  }
  int whole = -1;  // a stool that is drawn whole
  for (int i = 0; i < N * N; i++)
    if (word(i % N, i / N) == 0x148 && word(i % N, i / N + 1) == 0x149) whole = i;
  for (int i = 0; i < N * N; i++) {
    const int x = i % N, y = i / N;
    if (word(x, y) == 0x14d && word(x + 1, y) == 0x414d && word(x, y + 1) == 0x15d && word(x + 1, y + 1) == 0x415d) {
      int last = y;
      while (word(x, last + 2) == 0x14d && word(x, last + 3) == 0x15d) last += 2;
      if (word(x, last + 2) == 0x16d && inside[(last + 2) * N + x]) put(x, y, 2, 3, kBarrel, last, x);
    } else if (seen[i]) continue;
    else if (const int figure = Figure(word, x, y); figure && y + 3 < N && inside[i + 3 * N]) put(x, y, 4, 4, figure == 1 ? kFigure : figure == 2 ? kFigureWithTablet : kSkullBowl, y, x);
    else if (word(x, y) == 0x100 && word(x + 1, y) == 0x4100 && word(x, y + 1) == 0x110 && word(x, y + 2) == 0x112 && y + 2 < N && inside[i + 2 * N]) put(x, y, 2, 3, kKnight, y, x);
    else if (word(x, y) == 0x1c2 && word(x + 1, y) == 0x41c2 && word(x, y + 2) == 0x12c && y + 3 < N && inside[i + 2 * N]) put(x, y, 2, 4, kTorch, y, x);
    else if (word(x, y) == 0xe7 && word(x + 1, y) == 0x40e7 && word(x, y + 1) == 0xf7 && word(x, y + 2) == 0xe6 && word(x, y + 3) == 0xf6 && inside[i + 3 * N]) put(x, y, 2, 4, kPedestal, y, x);
    else if (!inside[i]) continue;
    else if ((word(x, y) == 0x1c0 || word(x, y) == 0x1e0) && word(x + 1, y) == (word(x, y) | 0x4000) && plan.kind[i] == RoomPlan::kThing) put(x, y, 2, 2, word(x, y) == 0x1c0 ? kFireBowl : kColdBowl, y, x);
    else if ((word(x, y) == 0x1e1 || word(x, y) == 0x1e2) && word(x + 1, y) == (word(x, y) | 0x4000) && word(x, y + 1) == word(x, y) + 0x10 && plan.kind[i] == RoomPlan::kThing) put(x, y, 2, 2, word(x, y) == 0x1e1 ? kChest : kOpenChest, y, x);
    else if (word(x, y) == 0x1e6 && word(x + 1, y) == 0x41e6 && word(x, y + 1) == 0x1f6 && word(x + 1, y + 1) == 0x41f6) put(x, y, 2, 2, kSpikes, y, x);
    else if ((word(x, y) & 0x43ff) == 0x1a0 && (word(x + 5, y) & 0x43ff) == 0x41a0 && (word(x, y + 2) & 0x3ff) == 0x194) put(x, y, 6, 3, kBasin, y, x);  // a tub that lies across
    else if (word(x, y) == 0x1a0 && word(x + 1, y) == 0x1a1 && word(x + 2, y) == 0x41a0 && word(x, y + 1) == 0x1a2 && word(x, y + 4) == 0x194) put(x, y, 3, 5, kBasin, y, x);
    else if (word(x, y) == 0x148 && word(x + 1, y) == 0x4148 && word(x, y + 1) == 0x149 && word(x + 1, y + 1) == 0x4149) put(x, y, 2, 2, kStool, y, x);
    else if (word(x, y) == 0x148 && word(x + 1, y) == 0x4148 && whole >= 0) put(x, y, 2, 2, kStool, whole / N, whole % N);  // behind a shelf
    else if (word(x, y) == 0x14e && word(x, y + 1) == 0x14e && word(x, y + 2) == 0x15e && word(x, y + 4) == 0x1ae) {
      int w = 1;
      while (w < 20 && word(x + w, y) != 0x414e) w++;
      put(x, y, w + 1, 5, kShelf, y, x);
    }
    else if (word(x, y) == 0x187 || word(x, y) == 0x18c) {
      const bool bed = word(x, y) == 0x18c;
      int w = 1, h = 1;
      while (w < 12 && word(x + w, y) != (bed ? 0x418c : 0x4187)) w++;
      while (h < 12 && word(x, y + h) != (bed ? 0x18b : 0x199)) h++;
      if (w < 12 && h < 12 && word(x + w, y + h) == (bed ? 0x418b : 0x4199)) put(x, y, w + 1, h + 1, bed ? kBed : kRoomTable, y, x);
    }
  }
  for (int i = 0; i + N + 1 < N * N; i++) {  // square stones, most of them can be pushed, and pots
    const int x = i % N, y = i / N;
    auto tile = [&](int k) { return s.words[cell(x + (k & 1), y + (k >> 1))] & 0xc3ff; };
    if (x + 1 >= N || plan.kind[i] != RoomPlan::kThing || !inside[i] || seen[i] || (!(tile(0) == 0x122 && tile(1) == 0x123 && tile(2) == 0x132 && tile(3) == 0x133) && !(tile(0) == 0x128 && tile(1) == 0x4128 && tile(2) == 0x138 && tile(3) == 0x4138))) continue;
    items.push_back({ x, y, x + 2, y + 2, {}, kNoFurniture, y, x });
    for (int k = 0; k < 4; k++) seen[i + (k & 1) + (k >> 1) * N] = 1;
  }
  for (int y = 0; y + 8 <= N; y++)  // the foot of the smiths' forge is a part of its trough of embers
    for (int x = 0; x + 6 <= N; x++) {
      if ((s.words[cell(x, y)] & 0x43ff) != 0x14a || (s.words[cell(x + 5, y)] & 0x43ff) != 0x414a || (s.words[cell(x + 2, y + 2)] & 0x43ff) != 0x1b3 || (s.words[cell(x + 2, y + 3)] & 0x43ff) != 0x1b4) continue;
      for (int cy = y; cy < y + 8; cy++)
        for (int cx = x; cx < x + 6; cx++) seen[cy * N + cx] = 1;
    }
  for (int i = 0; i < N * N; i++) {
    if (plan.kind[i] != RoomPlan::kThing || !inside[i] || seen[i]) continue;
    const uint8_t a = attr_[cell(i % N, i / N)];
    Item t{ N, N, 0, 0, { i }, kNoFurniture, 0, 0 };
    seen[i] = 1;
    for (size_t q = 0; q < t.cells.size(); q++) {
      const int x = t.cells[q] % N, y = t.cells[q] / N;
      t.x0 = std::min(t.x0, x), t.x1 = std::max(t.x1, x + 1), t.y0 = std::min(t.y0, y), t.y1 = std::max(t.y1, y + 1);
      for (int k = 0; k < 4; k++) {
        const int nx = x + (k == 0) - (k == 1), ny = y + (k == 2) - (k == 3), j = ny * N + nx;
        if (nx < 0 || ny < 0 || nx >= N || ny >= N || seen[j] || plan.kind[j] != RoomPlan::kThing || !inside[j] || (attr_[cell(nx, ny)] != a && !(attr_[cell(nx, ny)] < 5 && a < 5))) continue;
        seen[j] = 1, t.cells.push_back(j);
      }
    }
    items.push_back(t);
  }
  if (s.camp) items.clear();  // the tiles of the shores are no furniture, under the bridge stand things of their own
  std::sort(items.begin(), items.end(), [](const Item &a, const Item &b) { return a.y0 < b.y0; });
  pipes_.assign(h_, {});
  if (room.num_mouths) BuildPipes(room);
  row_start_[2].clear();
  size_t next = 0;
  // Where each thing stands. Guessed from its place, one at the foot of a wall would be taken to stand on top of it.
  std::vector<std::pair<size_t, float>> stands;  // from which vertex on, and the floor there
  auto keep = [&]() {
    if (!stands.empty())
      for (size_t i = stands.back().first; i < verts_.size(); i++) verts_[i].own = verts_[i].y - stands.back().second + 0.001f;  // never zero: that would be guessed again
    stands.clear();
  };
  for (int y = -my; y < h_ - my; y++) {
    keep();
    row_start_[2].push_back((int)verts_.size());
    verts_.insert(verts_.end(), pipes_[y + my].begin(), pipes_[y + my].end());
    // The lake under the bridge. Water lies a wall's height further north than it is drawn. The southern cliff, which
    // stands where it is drawn, hides about as much of the water before it from the camera. So the lake is shifted
    // south only as far as that leaves its drawn shore there in sight, evenly from shore to shore, as one even sheet of
    // its own: so no cracks open. Under the cliff it runs on in black.
    if (s.camp && y == 24) {
      static const int kFrom[][2] = { { 0, 81 }, { 20, 81 }, { 52, 113 }, { 68, 113 }, { 100, 145 }, { 110, 148 }, { 146, 148 }, { 156, 145 }, { 172, 129 }, { 188, 129 }, { 236, 81 }, { 256, 81 } };
      static const int kTo[][2] = { { 0, 222 }, { 36, 222 }, { 44, 214 }, { 92, 214 }, { 112, 196 }, { 180, 196 }, { 204, 222 }, { 256, 222 } };
      auto line = [](const int (*p)[2], int x) {
        while (x > p[1][0]) p++;
        return p[0][1] + (p[1][1] - p[0][1]) * (float)(x - p[0][0]) / (p[1][0] - p[0][0]);
      };
      const int kStepW = 4, kHidden = 48;
      auto at = [&](int X, int Y, int cx, int cy, float m) {
        const int u = X - 128, on = u < 0 ? -u : u > 256 ? 512 - u : u;
        const float from = line(kFrom, on), f = std::min(std::max((Y - 128 - from) / (line(kTo, on) - from), 0.0f), 1.0f);
        const float ou = mx * 8 + cx, ov = my * 8 + cy;
        return Vertex{ x0_ + mx * kCell + X, (float)-kCampDeep, y0_ + my * kCell + Y - kCampDeep + (kCampDeep - kHidden) * f, mx * 8 + (float)X, my * 8 + (float)Y, 0, 1, 0, m, 0, ou, ov, ou + kStepW, ov + kStepW };
      };
      for (int Y = 128; Y < 128 + 232; Y += kStepW)
        for (int X = 0; X < 512; X += kStepW) {
          const int u = X + kStepW / 2 - 128, on = std::min(std::max(u < 0 ? -u : u > 256 ? 512 - u : u, 0), 256);
          if (Y + kStepW <= 128 + kCampShore[on / 2] - 8 || Y >= 128 + kCampBelow[on / 2]) continue;
          const int cell = std::min(std::max(Y / 8 + my, 0), h_ - 1) * w_ + std::min(std::max(X / 8 + mx, 0), w_ - 1);
          const float m = kind_[cell] == kWater ? kMatWater : kMatGround;
          const Vertex q[4] = { at(X, Y, X, Y, m), at(X, Y + kStepW, X, Y, m), at(X + kStepW, Y + kStepW, X, Y, m), at(X + kStepW, Y, X, Y, m) };
          for (int e : { 0, 1, 2, 0, 2, 3 }) verts_.push_back(q[e]);
          if (Y + kStepW < 128 + kCampBelow[on / 2]) continue;
          Vertex under[4] = { q[1], q[1], q[2], q[2] };
          under[1].z += kHidden, under[2].z += kHidden;
          for (Vertex &w : under) {  // as black as the cliff is drawn there, where one does get to see it
            w.v = my * 8 + 128 + kCampBelow[on / 2] + 3.5f, w.v0 = w.v - 0.5f, w.v1 = w.v + 0.5f, w.material = kMatGround;
          }
          for (int e : { 0, 1, 2, 0, 2, 3 }) verts_.push_back(under[e]);
        }
    }
    if (s.camp && y == 24) EmitCamp(x0_ + mx * kCell + 128, y0_ + my * kCell + 128, mx * kCell + 128, my * kCell + 128, kCampDeep);
    for (int k = 0; k < room.num_bars; k++) {
      const int bx = room.bars[k] & 63, by = room.bars[k] >> 6, floor = (by + 3) * N + bx + 4;
      if (y == by + 4 && inside[floor]) EmitBars(x0_ + (bx + mx) * kCell, y0_ + (by + 4 + my) * kCell + 4, level[floor]);
    }
    for (; next < items.size() && items[next].y0 <= y; next++) {
      const Item &t = items[next];
      keep();
      const int under = !t.form ? (t.cells.empty() ? t.y0 * N + t.x0 : *std::max_element(t.cells.begin(), t.cells.end()))
                                : (t.form == kBarrel ? t.like + 2 : t.form == kTorch || t.form == kPedestal || (t.form >= kFigure && t.form <= kSkullBowl) ? t.y0 + 3 : t.y0) * N + t.x0;
      stands.push_back({ verts_.size(), level[under] });
      if (t.form) {
        const float g = level[(t.form == kBarrel ? t.like + 2 : t.form == kTorch || t.form == kPedestal || (t.form >= kFigure && t.form <= kSkullBowl) ? t.y0 + 3 : t.y0) * N + t.x0];
        if (getenv("FURN")) fprintf(stderr, "FURN %d %d,%d %dx%d\n", t.form, t.x0, t.y0, t.x1 - t.x0, t.y1 - t.y0);
        EmitFurniture(t.form, (t.x1 - t.x0) * kCell, (t.y1 - t.y0) * kCell, x0_ + (t.x0 + mx) * kCell, y0_ + (t.y0 + my) * kCell + g, (t.from + mx) * kCell, (t.like + my) * kCell, g);
        continue;
      }
      if (t.cells.empty()) {
        const float u = (t.x0 + mx) * kCell, v = (t.y0 + my) * kCell, g = level[t.y0 * N + t.x0];
        if ((s.words[cell(t.x0, t.y0)] & 0x3ff) == 0x128) EmitRoomPot(u, v, g, s.skulls);
        else AppendBlock(verts_, x0_ + u, y0_ + v + g, g, u, v, kMatObject);
        continue;
      }
      const int wide = (t.x1 - t.x0) * 8, rows = (t.y1 - t.y0) * 8;
      std::vector<uint8_t> on(wide * rows, 0);
      for (int c : t.cells) {
        // The floor around it is part of the drawing. Compare with the same cell of the pattern.
        const int cx = c % N, cy = c / N, word = s.words[cell(cx, cy)];
        int best = -1, near = 1 << 20;
        for (int fy = cy & 1; fy < N; fy += 2)
          for (int fx = cx & 3; fx < N; fx += 4) {
            const int j = fy * N + fx, d = std::abs(fx - cx) + std::abs(fy - cy);
            if (d < near && inside[j] && plan.kind[j] == RoomPlan::kFloor && attr_[cell(fx, fy)] == 0 && area[j] == area[c]) best = s.words[cell(fx, fy)], near = d;
          }
        for (int k = 0; k < 64; k++) {
          const int p = pixel(word, k & 7, k >> 3);
          const int f = best >= 0 ? pixel(best, k & 7, k >> 3) : -1;
          if (f >= 0 && s.cgram[p] == s.cgram[f] && s.full_colours[p] == s.full_colours[f]) continue;
          on[((cy - t.y0) * 8 + (k >> 3)) * wide + (cx - t.x0) * 8 + (k & 7)] = 1;
        }
      }
      // Only what is connected with the outside is floor.
      std::vector<uint8_t> out(wide * rows, 0);
      std::vector<int> queue;
      auto reach = [&](int px, int py) {
        if (px >= 0 && py >= 0 && px < wide && py < rows && !on[py * wide + px] && !out[py * wide + px]) out[py * wide + px] = 1, queue.push_back(py * wide + px);
      };
      std::vector<uint8_t> mine((wide / 8) * (rows / 8), 0);
      for (int c : t.cells) mine[(c / N - t.y0) * (wide / 8) + c % N - t.x0] = 1;
      for (int k = 0; k < wide * rows; k++) {
        const int px = k % wide, py = k / wide;
        if (px == 0 || py == 0 || px == wide - 1 || py == rows - 1 || !mine[py / 8 * (wide / 8) + px / 8]) reach(px, py);
      }
      for (size_t q = 0; q < queue.size(); q++) {
        const int px = queue[q] % wide, py = queue[q] / wide;
        reach(px - 1, py), reach(px + 1, py), reach(px, py - 1), reach(px, py + 1);
      }
      for (int k = 0; k < wide * rows; k++) on[k] = !out[k] && mine[k / wide / 8 * (wide / 8) + k % wide / 8];
      // A rail is one cell wide everywhere.
      bool rail = t.cells.size() > 3 && (attr_[cell(t.cells[0] % N, t.cells[0] / N)] & 0xfe) == 2;
      for (int c = 0; c < (int)mine.size() && rail; c++) {
        const int w = wide / 8, x = c % w, y = c / w;
        rail = !(x + 1 < w && y + 1 < rows / 8 && mine[c] && mine[c + 1] && mine[c + w] && mine[c + w + 1]);
      }
      if (rail && getenv("RAILS")) fprintf(stderr, "RAIL %d,%d %dx%d\n", t.x0, t.y0, wide / 8, rows / 8);
      float foot = level[*std::max_element(t.cells.begin(), t.cells.end())];
      for (int c : t.cells)  // the rim of a low platform at the wall stands out a little above it, on both sides of the steps alike
        for (int k = 0; k < 4 && rail; k++) {
          const int nx = c % N + (k == 0) - (k == 1), ny = c / N + (k == 2) - (k == 3), a = nx < 0 || ny < 0 || nx >= N || ny >= N ? -1 : plan.area[ny * N + nx];
          if (a >= 0 && plan.framed[a] == 2) foot = level[ny * N + nx] - kCell / 2;
        }
      const uint8_t type = attr_[cell(t.cells[0] % N, t.cells[0] / N)];
      const bool shaped = rail || (t.cells.size() != mine.size() && !(type >= 0x70 && type < 0x80));
      if (s.skulls && (type & 0xf0) == 0x70 && t.cells.size() == 4) {  // a pot of the dark world: only the skull, see EmitRoomPot
        skull_pots_.push_back({ x0_ + (t.x0 + mx) * kCell, y0_ + (t.y0 + my) * kCell + foot, foot });
        continue;
      }
      if (!shaped) EmitThing(false, on, wide, rows, type, (t.x0 + mx) * kCell, (t.y0 + my) * kCell, foot, type == 0x27 && std::min(wide, rows) <= 24 && std::max(wide, rows) >= 40 ? 8 : 0);
      // Rails and low walls that turn have their front at each of their lower edges: one body for all columns that end in the same row.
      for (int end = 1; end <= rows / 8 && shaped; end++)
        for (int x = 0, w = wide / 8; x < w; x++) {
          std::vector<uint8_t> part;
          const int x0 = x;
          for (; x < w && mine[(end - 1) * w + x] && (end == rows / 8 || !mine[end * w + x]); x++) {
            part.resize(wide * end * 8, 0);
            for (int cy = end - 1; cy >= 0 && mine[cy * w + x]; cy--)
              for (int py = cy * 8; py < cy * 8 + 8; py++) std::copy_n(on.begin() + py * wide + x * 8, 8, part.begin() + py * wide + x * 8);
          }
          if (x > x0) EmitThing(rail, part, wide, end * 8, type, (t.x0 + mx) * kCell, (t.y0 + my) * kCell, foot, rail ? 0 : 8);
        }
      // Bottles on a counter: bare wood covers their drawing, they stand on it.
      for (int c : t.cells) {
        const int cx = c % N, cy = c / N;
        if (word(cx, cy) != 0x192 || word(cx, cy + 1) != 0x1aa) continue;
        int like = -1;
        for (int d : t.cells)
          if (word(d % N, d / N) == 0x147 && word(d % N, d / N + 1) == 0x157 && (like < 0 || std::abs(d % N - cx) + std::abs(d / N - cy) < std::abs(like % N - cx) + std::abs(like / N - cy))) like = d;
        if (like < 0) continue;
        const float high = level[*std::max_element(t.cells.begin(), t.cells.end())] + ThingHeight(rows), X = x0_ + (cx + mx) * kCell, Z = y0_ + (cy + my) * kCell + high;
        const float lu = (like % N + mx) * kCell, lv = (like / N + my) * kCell;
        auto at = [&](float x, float z) { return Vertex{ X + x, high + 0.06f, Z + z, lu + x, lv + z, 0, 1, 0, kMatObject, 0, lu, lv, lu + 8, lv + 16 }; };
        Quad(at(0, 0), at(0, 13), at(8, 13), at(8, 0));
        EmitFurniture(kBottle, 8, 16, X, Z, (cx + mx) * kCell, (cy + my) * kCell, high);
      }
    }
  }
  keep();
  row_start_[2].push_back((int)verts_.size());
}

void Terrain::SeenFrom(float wx, float wy, uint8_t *cells) const {
  const int cx = (int)std::floor((wx - x0_) / kCell), cy = (int)std::floor((wy - y0_) / kCell);
  auto kind = [&](int x, int y) { return x < 0 || y < 0 || x >= w_ || y >= h_ ? 2 : (int)room_door_[I(x, y)]; };
  for (int i = 0; i < kSeen * kSeen; i++) {
    const int dx = i % kSeen - kSeen / 2, dy = i / kSeen - kSeen / 2, n = std::max(std::max(std::abs(dx), std::abs(dy)) * 2, 1);
    int walls = 0;
    bool open = true;
    for (int k = 1; k <= n && open; k++) {
      const int x = cx + (int)std::floor(dx * (float)k / n + 0.5f), y = cy + (int)std::floor(dy * (float)k / n + 0.5f), what = kind(x, y);
      if (what >= 2) walls++;
      open = what == 3 || what == 2 ? walls <= 14 : !walls;  // it shines onto a wall, but not on what is behind it
    }
    cells[i] = open ? 255 : 0;
  }
}

float Terrain::LowerAt(float wx, float wy) const {
  const int x = (int)std::floor((wx - x0_) / kCell), y = (int)std::floor((wy - y0_) / kCell);
  if (!room_ || room_under_.empty() || x < 1 || y < 1 || x + 1 >= w_ || y + 1 >= h_) return kNothing;
  // Who stands at the wall beyond the bridge has his feet at the edge of its first cell.
  float h = room_under_[I(x, y)];
  if (h == kNoFloor) h = room_under_[I(x, (int)std::floor((wy - 5 - y0_) / kCell))];
  return h != kNoFloor ? h : kNothing;
}

float Terrain::RoomGround(float fx, float fy) const {
  const int x = (int)fx, y = (int)fy;
  return room_high_[I(x, y)] + (room_low_[I(x, y)] - room_high_[I(x, y)]) * (fy - y);
}

}  // namespace hd2d

void Hd2dRoom_Furniture(const uint16_t *words, uint8_t *attr, int stride) {
  const int N = hd2d::RoomPlan::kN;
  auto word = [&](int x, int y) { return x >= 0 && y >= 0 && x < N && y < N ? words[y * stride + x] & 0xc3ff : -1; };
  auto barrel = [&](int x, int y) { const int t = word(x, y) & 0x3ff; return word(x, y) >= 0 && (t == 0x14d || t == 0x15d || t == 0x16d); };
  for (int y = 1; y + 2 < N; y++)  // a curtain that hides a way in the wall: as long as it hangs there it is a part of the wall
    for (int x = 0; x + 3 < N; x++) {
      if ((word(x, y) & 0x3ff) != 0x148 || (word(x + 1, y) & 0x3ff) != 0x149 || (word(x, y + 1) & 0x3ff) != 0x168 || (word(x + 1, y + 1) & 0x3ff) != 0x169 || attr[y * stride + x + 1] < 0x80) continue;
      for (int k = 0; k < 4; k++) attr[(y + (k >> 1)) * stride + x + 1 + (k & 1)] = 0x6c;
      for (int cy = y - 1; cy >= 0; cy--)
        for (int cx = x + 1; cx < x + 3; cx++) if (attr[cy * stride + cx] >= 0x80) attr[cy * stride + cx] = 1;
    }
  for (int y = 0; y + 3 < N; y++)  // a face in the northern wall that spits water: the water below it is drawn on the floor and no part of the wall
    for (int x = 1; x + 4 < N; x++) {
      if (word(x, y) != 0x180 || word(x, y + 2) != 0x1a0 || (word(x, y + 3) & 0x3ff) != 0x1b3) continue;
      const uint8_t left = attr[(y + 3) * stride + x - 1], right = attr[(y + 3) * stride + x + 4];
      if (left == right && !hd2d::WallType(left) && !hd2d::Ledge(left) && !hd2d::Slope(left)) for (int k = 0; k < 4; k++) attr[(y + 3) * stride + x + k] = left;
    }
  for (int y = 0; y < N; y++)
    for (int x = 0; x < N; x++) {
      if (const uint8_t a = attr[y * stride + x]; (a == 2 || a == 0x27) && hd2d::Figure(word, x, y))
        for (int k = 0; k < 16; k++) attr[(y + k / 4) * stride + x + k % 4] = a;
      if (barrel(x, y)) {
        // In the rows of the wall behind it, the wall goes on there.
        int a = x, b = x;
        while (barrel(a, y)) a--;
        while (barrel(b, y)) b++;
        const int left = a >= 0 ? attr[y * stride + a] : -1, right = b < N ? attr[y * stride + b] : -1;
        const bool wall = (left == 4 || left == 1 || right == 4 || right == 1) && left != 0 && right != 0;
        const uint8_t as = !wall ? 2 : left == 4 || right == 4 ? 4 : 1;
        for (; x < b; x++) attr[y * stride + x] = as;
      }
      if (word(x, y) == 0x1c2 && word(x + 1, y) == 0x41c2 && word(x, y + 2) == 0x12c && attr[y * stride + x] == 0) attr[y * stride + x] = attr[y * stride + x + 1] = 0x27;  // the upper part of a torch
      if (word(x, y) == 0xe7 && word(x + 1, y) == 0x40e7 && word(x, y + 1) == 0xf7 && word(x, y + 2) == 0xe6 && word(x, y + 3) == 0xf6)
        for (int k = 0; k < 8; k++) attr[(y + k / 2) * stride + x + k % 2] = 2;
      if (word(x, y) == 0x14e && word(x, y + 1) == 0x14e && word(x, y + 2) == 0x15e && word(x, y + 3) == 0x16e && word(x, y + 4) == 0x1ae)
        for (int cy = y; cy < y + 5; cy++)
          for (int cx = x; cx < N && (cx == x || word(cx - 1, y) != 0x414e); cx++) attr[cy * stride + cx] = 2;
    }
}

int Hd2dRoom_Group(const uint16_t *words, const uint8_t *attr, const uint8_t *low, int x, int y, int far) {
  static hd2d::RoomPlan plan;
  static std::vector<uint16_t> old_words;
  static std::vector<uint8_t> old_attr;
  std::vector<uint16_t> w(words, words + 4096);
  std::vector<uint8_t> a(attr, attr + 4096);
  if (w != old_words || a != old_attr) {
    old_words = w, old_attr = a;
    Hd2dRoom_Furniture(words, a.data(), 64);
    plan.Make(words, a.data(), low, 64);
  }
  return plan.GroupAt(x, y, far);
}

void Hd2dRoom_GroupMap(const uint16_t *words, const uint8_t *attr, const uint8_t *low, int16_t *groups) {
  static hd2d::RoomPlan plan;
  std::vector<uint8_t> a(attr, attr + 4096);
  Hd2dRoom_Furniture(words, a.data(), 64);
  plan.Make(words, a.data(), low, 64);
  for (int i = 0; i < 4096; i++) groups[i] = (int16_t)plan.GroupAt(i & 63, i >> 6, 4);
}
