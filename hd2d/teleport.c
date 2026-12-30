#include <stdio.h>
#include <string.h>
#include "src/types.h"
#include "src/variables.h"
#include "src/zelda_rtl.h"
#include "src/assets.h"
#include "src/dungeon.h"
#include "src/load_gfx.h"
#include "hd2d/teleport.h"

// The rooms of this dungeon in the order of its map, floor by floor.
static int Rooms(uint8 *rooms) {
  const MemBlk map = kDungMap_FloorLayout(cur_palace_index_x2 >> 1);
  int count = 0;
  for (size_t i = 0; i < map.size && count < 256; i++) {
    int k = 0;
    while (k < count && rooms[k] != map.ptr[i]) k++;
    if (k == count && map.ptr[i] != 0x0f) rooms[count++] = map.ptr[i];
  }
  return count;
}

// A way in or out: a door or stairs.
static bool Way(uint8 a) { return (a >= 0x80 && a < 0xa0) || (a >= 0x30 && a < 0x40) || (a >= 0x1d && a <= 0x1f) || (a >= 0x3d && a <= 0x3f) || a == 0x5e || a == 0x5f; }

// Marks the floor he could really be on: pieces that a door or stairs lead to. The quarters a room does not use
// are floor as well, but nothing leads into them.
static void Reachable(uint8 *real) {
  uint16 queue[4096];
  uint8 seen[4096] = { 0 };
  memset(real, 0, 4096);
  for (int from = 0; from < 4096; from++) {
    if (seen[from] || dung_bg2_attr_table[from] != 0) continue;
    int head = 0, tail = 0;
    bool way = false;
    queue[tail++] = from, seen[from] = 1;
    while (head < tail) {
      const int at = queue[head++], x = at & 63, y = at >> 6;
      static const int8 kX[4] = { -1, 1, 0, 0 }, kY[4] = { 0, 0, -1, 1 };
      for (int d = 0; d < 4; d++) {
        const int nx = x + kX[d], ny = y + kY[d];
        if (nx < 0 || ny < 0 || nx > 63 || ny > 63) continue;
        const int n = ny * 64 + nx;
        if (Way(dung_bg2_attr_table[n])) way = true;
        else if (!seen[n] && dung_bg2_attr_table[n] == 0) seen[n] = 1, queue[tail++] = n;
      }
    }
    if (way) for (int i = 0; i < tail; i++) real[queue[i]] = 1;
  }
}

// Free floor for his body, with room around it.
static bool Floor(const uint8 *real, int cx, int cy, int around) {
  for (int y = cy - around; y < cy + 2 + around; y++)
    for (int x = cx - around; x < cx + 2 + around; x++)
      if (x < 0 || y < 0 || x > 63 || y > 63 || dung_bg2_attr_table[y * 64 + x] != 0 || !real[y * 64 + x]) return false;
  return true;
}

static void PutLink(void) {
  const int left = link_x_coord & ~511, top = link_y_coord & ~511;
  uint8 real[4096];
  Reachable(real);
  bool any = false;
  for (int i = 0; i < 4096; i++) any |= real[i];
  if (!any) for (int i = 0; i < 4096; i++) real[i] = 1;  // a room without doors on its floor
  // With room around him if there is such a place, and then the closest to the middle of the room.
  for (int around = 3; around >= 0; around--) {
    int best = 1 << 30, bx = 0, by = 0;
    for (int y = 1; y < 62; y++)
      for (int x = 1; x < 62; x++) {
        const int d = (x - 31) * (x - 31) + (y - 31) * (y - 31);
        if (d < best && Floor(real, x, y, around)) best = d, bx = x, by = y;
      }
    if (best == 1 << 30) continue;
    link_x_coord = left + bx * 8, link_y_coord = top + by * 8 - 8;
    break;
  }
  link_is_on_lower_level = 0;
  // In which quarter of the room he is now and how far the picture may move there.
  const int qx = link_x_coord & 256, qy = link_y_coord & 256;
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

void Hd2dRooms_Step(int by, char *to, int size) {
  if (main_module_index != 7 || submodule_index != 0 || (uint8)cur_palace_index_x2 == 0xff) {
    snprintf(to, size, "Raumsprung nur in einem Dungeon, wenn Link frei steht");
    return;
  }
  uint8 rooms[256];
  const int count = Rooms(rooms);
  if (!count) return;
  int at = 0;
  while (at < count && rooms[at] != (uint8)dungeon_room_index) at++;
  at = at == count ? 0 : (at + by + count) % count;
  submodule_index = 21, subsubmodule_index = 0;  // like a warp tile
  BYTE(dungeon_room_index_prev) = dungeon_room_index, BYTE(dungeon_room_index) = rooms[at];
  for (int i = 0; i < 400 && (i < 10 || submodule_index != 0); i++) ZeldaRunFrame(0);
  InitializeTilesets();
  PutLink();
  link_health_current = link_health_capacity, link_incapacitated_timer = 0, countdown_for_blink = 90;
  for (int k = 0; k < 4; k++) ZeldaRunFrame(0);
  snprintf(to, size, "Dungeon %d - Raum %02X (%d von %d)", (uint8)cur_palace_index_x2 >> 1, rooms[at], at + 1, count);
  printf("%s, Link %d,%d\n", to, link_x_coord, link_y_coord);
}
