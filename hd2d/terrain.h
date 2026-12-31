// Turns the flat overworld tilemap into 3D geometry.
//
// The original art is drawn in an oblique projection: a wall that is n pixels
// high covers n pixel rows of the map. A map pixel (x, y) at height h therefore
// belongs at the 3D position (x, h, y + h). Everything in here only has to find
// out h; the collision types and priority bits of the game tell most of it.
#pragma once
#include <stdlib.h>

// Rooms are one height map that lies on the drawing. HD2D_MAP=0 builds them as before, for comparing.
inline bool Hd2dHeightMap() {
  static const bool on = !getenv("HD2D_MAP") || getenv("HD2D_MAP")[0] != '0';
  return on;
}

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <map>
#include <utility>
#include <vector>
#include "hd2d/scene.h"

namespace hd2d {

// kMatSouth: a wall that we see from behind, it never hides figures and things
// kMatLid: the pattern around a room at the height of its walls. Its nx says how much one sees through it
// kMatLoose: solid like an object, but with a sprite as its picture
// kMatCrown: the same, and Link can be seen behind it like behind the other trees
// kMatHollow, kMatJamb: the back and the sides of a doorway, darker the deeper one looks; still ground or a wall in the south
// Below 0 it is ground that sways in the wind, the more the further below: the leaves of bushes.
constexpr float kMatGround = 0, kMatSouth = 0.02f, kMatHollow = 0.006f, kMatJamb = 0.008f, kMatHollowSouth = 0.022f, kMatJambSouth = 0.024f, kMatPlatform = 0.06f, kMatSheer = 0.07f, kMatLid = 0.15f, kMatSky = 0.25f, kMatAbyss = 0.3f, kMatObject = 1, kMatBlade = 1.25f, kMatFlame = 1.4f, kMatSprite = 2, kMatLoose = 2.25f, kMatCrown = 2.4f, kMatWater = 3, kMatLawn = 4;

struct Spot { float x, y, z; };

struct Vertex {
  float x, y, z;
  float u, v;       // map texture pixels
  float nx, ny, nz;
  float material;
  float lean;       // height above the foot of an upright card, 0 for everything solid,
                    // -1 for solid things with lawn painted around them, -1 - n if they
                    // also cover figures up to n pixels in front of them
  float u0, v0, u1, v1;  // texels outside of this rectangle are never sampled
  float own;             // of its height: what is its own and does not grow with steeper walls, 0 for floor and walls
};

// Adds the solid shape of a stone. x, y: overworld position of the upper left corner
// of its drawing; u, v: the same corner in the texture; level: height of its middle.
void AppendStone(std::vector<Vertex> &out, int size, float x, float y, float u, float v, float material, float level,
                 const std::function<float(float, float)> &foot_height);

// Adds a round bush. x, z: the centre of its foot in the 3D world; u, v: upper left corner of its drawing.
// A big head of stone out of its drawing: <wide> by <rows> pixels at u, v. X, z, level: its place and the ground.
// In columns ramp0 to ramp1 something lies in front of its mouth, that part of the head stands on its own row.
struct HeadShape {
  int wide, rows, ramp0, ramp1;
  float tall, x, z, level, u, v, material;
  std::vector<uint8_t> in, hole, line;  // which pixels belong to it, which of them are open, which are black lines
};
void AppendHead(std::vector<Vertex> &out, const HeadShape &s);
// A ball with its drawing seen from the camera. x, y, z: its middle; pitch: of the camera.
void AppendBall(std::vector<Vertex> &out, float x, float y, float z, float radius, float stretch, float pitch, float u, float v, float material);
void AppendCrown(std::vector<Vertex> &out, float x, float z, float level, float u, float v, float high, float material);  // of a big tree; u: its middle, high: rows of the drawing
void AppendMantle(std::vector<Vertex> &out, float x, float z, float level, float u, float v, float material);  // z: its front
void AppendAltar(std::vector<Vertex> &out, float x, float z, float level, float u, float v, float material);  // z: its front
void AppendBlock(std::vector<Vertex> &out, float x, float z, float level, float u, float v, float material);  // a square stone in a room
void AppendBumper(std::vector<Vertex> &out, float x, float z, float level, float u, float v, const uint32_t *drawing, int stride, float material);  // x, z: its middle; drawing: 32 x 32 pixels
void AppendSpikes(std::vector<Vertex> &out, float x, float z, float level, float u, float v, float material);  // a block with spikes in a room
void AppendSign(std::vector<Vertex> &out, float x, float z, float level, float u, float v, float material);
void AppendPot(std::vector<Vertex> &out, float x, float z, float level, float u, float v, float down, bool neck, float material);
void AppendBush(std::vector<Vertex> &out, float x, float z, float level, float u, float v, float material);

// A cell of the map texture below the map itself.
struct SpareCell {
  uint16_t word;
  uint8_t look;
  enum : uint8_t { kEmpty, kWhole, kNoGreen, kPainted } part;  // kNoGreen: without the shadow drawn on the lawn, kPainted: word - 1 is a cell of our own
};

// The parts of a room of the game: 64 x 64 cells, often with several small rooms in it.
struct RoomPlan {
  enum { kN = 64 };
  enum : uint8_t { kFloor, kSlope, kSteps, kThing, kWall, kDoor, kOut };
  uint8_t kind[kN * kN];
  std::vector<std::pair<int, int>> dams;  // upper left corners
  bool open_sky = false;     // around the room is nothing but the sky
  int out_x = 0, out_y = 0;   // where the pattern beyond the walls is found, 4 x 2 cells
  std::vector<uint8_t> blank;  // ways behind doors, on which nothing is drawn
  std::vector<uint8_t> hung;   // banners: wall with a drawing of its own
  std::vector<int> area;   // connected floor each cell belongs to or -1
  std::vector<int> group;  // of an area: the areas one sees together
  std::vector<int> drop;   // of an area: how many cells it lies lower
  std::vector<int> ledge;  // of an area: how many cells of wall lead up from it to a ledge, for its pits
  std::vector<int> bank;           // of an area: width of the slope around it
  std::vector<int> lift;           // of an area: cells above the floor around it
  std::vector<uint8_t> raised;     // of an area: on top of a platform
  std::vector<uint8_t> framed;     // areas on a low platform whose rim is made of things
  std::vector<uint8_t> on_island;  // cells of such platforms
  int areas = 0;
  void Make(const uint16_t *words, const uint8_t *attr, const uint8_t *low, int stride);
  int GroupAt(int x, int y, int far) const;  // of the floor next to a cell
};

class Terrain {
public:
  // Whole rows of the map's width, to be drawn below it in the texture.
  bool woods() const { return !painted_.empty(); }  // full of trees with painted leaves
  void RowsFromFront(int layer, float top, float bottom, std::vector<int> *first, std::vector<int> *count) const;
  const std::vector<SpareCell> &spare() const { return spare_; }
  const std::vector<std::array<uint8_t, 64>> &painted() const { return painted_; }
  void Build(const Hd2dScene &s);
  // If nothing but high grass, bushes, stones and pots has gone since then: takes them away and returns true.
  // Then only the vertices in these ranges, first and end, have changed.
  float wall_top() const { return lid_h_; }  // height of the walls of a room
  bool Clear(const Hd2dScene &s, std::vector<std::pair<int, int>> *changed);
  // Was it built for this place? And for this very map?
  bool BuiltFor(int x0, int y0, int w, bool dark) const { return !room_ && x0_ == x0 && y0_ == y0 && w_ == w && dark_ == dark && !seen_words_.empty(); }
  bool Same(const Hd2dScene &s) const;
  void SetLeafPitch(float pitch) { leaf_pitch_ = pitch; }
  float leaf_pitch() const { return leaf_pitch_; }
  bool leaves() const { return leaves_; }
  // Cells on each side of what can be lifted, cut or hammered down, 0 for everything else.
  static int LooseSize(int shape) { return shape == kSmallStoneShape || shape == kBushShape || shape == kPeg ? 2 : shape == kBigStoneShape || shape == kRockPile ? 4 : 0; }
  bool ClearRoom(const Hd2dScene &s, std::vector<std::pair<int, int>> *changed);  // the same inside

  const std::vector<Vertex> &vertices() const { return verts_; }

  // Vertex range of all map rows between two overworld y positions, for the lawn
  // around the map (0), the ground (1) and the objects (2).
  enum { kLayers = 3 };
  void Rows(int layer, float top, float bottom, int *first, int *count) const;

  // Ground height at an overworld pixel position.
  int Abyss() const { return abyss_; }
  bool SandAt(float wx, float wy) const;        // the sand of the desert, where one leaves footprints
  bool HighGrassAt(float wx, float wy) const;   // the blades that can be cut
  bool GrassAt(const Hd2dScene &s, float wx, float wy, bool earth = false) const;  // open lawn, no bridge, stairs or paved way
  int DepthAt(float wx, float wy) const;        // around Death Mountain: 1 the sky, 2 the chasm, 0 the mountain itself
  float DepthEdge(float wx, float wy) const;    // 1 far inside of them, 0 on the mountain
  static constexpr float kNothing = 1e9f;
  bool Rung(float wx, float wy) const;      // stairs or a ladder of the overworld
  float LowerAt(float wx, float wy) const;  // the floor below a bridge, kNothing where there is none
  float GroundAt(float wx, float wy, bool below = false) const;  // below: of the lower floor, if there is one under a bridge
  // Says how much of the height of these triangles is their own, above the ground below them.
  void KeepShape(Vertex *v, size_t count) const;
  bool UnderBridge(float wx, float wy) const;  // the lower floor goes on there below the upper one
  bool WaterAt(float wx, float wy) const;
  void Freeze(bool on) { frozen_ = on; }  // from then on the shallow water is none any more
  bool Shallows() const { return shallows_; }  // there is water that can freeze
  bool PoolAt(float wx, float wy) const {  // the same inside of rooms
    const int x = (int)std::floor((wx - x0_) / 8), y = (int)std::floor((wy - y0_) / 8);
    return !room_ ? WaterAt(wx, wy) : !kind_.empty() && x >= 0 && y >= 0 && x < w_ && y < h_ && kind_[y * w_ + x] == kWater;
  }
  bool FloorAt(float wx, float wy) const {  // inside: the floor of a room one sees
    const int x = (int)std::floor((wx - x0_) / 8), y = (int)std::floor((wy - y0_) / 8);
    return x >= 0 && y >= 0 && x < w_ && y < h_ && room_door_.size() > (size_t)I(x, y) && room_door_[I(x, y)] == 0;
  }
  // Whether a house, tree or hedge is drawn at this point of the map, and how high above zero its surface is there.
  bool TopAt(float wx, float wy, float *high) const;
  struct Foot { float x, y, z; };
  const std::vector<Foot> &feet() const { return feet_; }  // of the falling water: place on the map (x, z) and height (y), for each cell of its width
  // How far to the front someone on a ladder must be drawn: ahead of its rungs, also of those
  // below that stand out over its foot. Elsewhere just the place of the ground.
  float FeetAt(float wx, float wy, float door_y, bool below) const;  // GroundAt for who walks there
  float LadderFront(float wx, float wy) const;
  // Inside of a door in a northern wall: where the wall stands. Its lintel hides who has walked in.
  struct SkullPot { float x, z, level; };
  const std::vector<SkullPot> &skull_pots() const { return skull_pots_; }
  bool open_sky() const { return open_sky_; }  // the balcony of Agahnim
  bool indoors() const { return room_; }
  enum { kBurns, kDoorLight, kWindowLight, kLampLight };
  struct Fire { float x, high, z; int kind; };  // in the 3D world, but high in pixels of the map
  const std::vector<Fire> &fires() const { return fires_; }  // the burning torches and bowls of a room; outside what shines in the evening
  enum { kSeen = 32 };
  void SeenFrom(float wx, float wy, uint8_t *cells) const;  // kSeen x kSeen cells around a place in a room: 255 where its light gets to, walls included
  enum Way { kNoDoor, kNorth, kSouth, kWest, kEast };  // on which side of the room a door is
  // Who walks into an opening in a wall: where the lower edge of what is drawn above it is in the world.
  // Under the hedges of the maze, which are lower than a figure: the height of their lower side, or kNothing.
  float HedgeOver(float wx, float wy) const;
  bool InLog(float wx, float wy) const;  // inside of any log
  // In the log with a closed end, or already beyond it: the upper edge of its mouth.
  bool LogOver(float wx, float wy, Spot *at) const;
  bool LintelAt(const Hd2dScene &s, float wx, float wy, Spot *at, float *front = nullptr);  // front: how far he has to come forward so that the wall does not swallow him, 0 if it stands behind him

  Way DoorAt(float wx, float wy, float *edge) const;   // who is in it or already behind it; edge: where the room begins

  // Writes the ground heights and the kind of all cells, for checks.
  void Dump(const char *path) const;

  int refused_ = 0;  // for checks: why it had to be built again
private:
  bool shallows_ = false, frozen_ = false;
  std::vector<uint8_t> icy_;  // the cells that freeze
  enum Kind : uint8_t { kFlat, kWater, kCliff, kStairs, kFace, kWall, kTop, kRoof, kCanopy };
  struct Corners { float nw, ne, sw, se; };  // absolute heights of a cell's corners

  int yard_ = -1;  // a cell of plain wall in the yard of the desert palace, -1: not on this map
  int I(int x, int y) const { return y * w_ + x; }
  bool FitsModel(int x, int y, int w, int h) const {
    return x >= 0 && y >= 0 && w > 0 && h > 0 && w <= w_ - x && h <= h_ - y;
  }
  // The wall at the back of that yard and the two along the way out of it: only drawn from above, without a front.
  bool YardBack(int i) const {
    if (yard_ < 0 || from_[i] < 0) return false;
    const int x = from_[i] % 512, y = from_[i] / 512;
    return y < 424 && ((y >= 422 && x >= 28 && x < 48 && x != 37 && x != 38) || (y >= 418 && (x == 35 || x == 36 || x == 39 || x == 40)));
  }
  int V(int x, int y) const { return y * (w_ + 1) + x; }
  bool IsObject(Kind k) const { return k >= kFace; }

  // Inside of houses, caves and dungeons, see rooms.cpp.
  void BuildGrove(const Hd2dScene &s);  // the clearing of the Master Sword, see grove.cpp
  void BuildRoom(const Hd2dScene &s);
  void BuildOneRoom(const Hd2dScene &s, const Hd2dRoom &room);
  // An open doorway: where its drawing lies on the map and which way it leads. The wall there is pressed in like a tub.
  struct Tub {
    float u0, v0, u1, v1, dx, dz, n[3];  // n: out of the wall, the same for all of its pieces
    float x, y, width;                   // where the way meets the floor, and how wide it is
    bool stairs;                         // steps are drawn in it, they are seen at its back
    float lintel;                        // how far in the drawn frame at its back begins
    float rim[4][3], frame[4][3];        // the opening and the stone frame around it: a * u + b * v - c is how far inside an edge
  };
  std::vector<Tub> tubs_;
  void AddTub(float x, float y, float width, float dx, float dz, bool stairs, bool gable, float lintel);
  void LeanTubs();
  void PressTubs(std::vector<Vertex> *out, const Vertex *begin, const Vertex *end) const;
  void EmitCamp(float X, float Z, float U, float V, float deep);  // the solid things of the camp under the bridge
  static const int kCampDeep = 44;  // the height of the wall under it, as it is drawn: a third more than in the dungeons
  void EmitBalcony(const Hd2dScene &s, const Hd2dRoom &room, int row);
  bool open_sky_ = false;
  std::vector<SkullPot> skull_pots_;  // where the pots of the rooms are skulls
  void BuildPipes(const Hd2dRoom &room);
  void EmitBars(float x, float z, float level);
  void EmitThings(const Hd2dScene &s, const Hd2dRoom &room, const RoomPlan &plan, const std::vector<int> &area, const std::vector<int> &inside, const std::vector<float> &level);
  void EmitRoomPot(float u, float v, float level, bool skull);
  static float ThingHeight(int rows);
  enum Furniture { kNoFurniture, kBarrel, kStool, kRoomTable, kBed, kShelf, kFigure, kFigureWithTablet, kSkullBowl, kTorch, kPedestal, kFireBowl, kColdBowl, kChest, kOpenChest, kBasin, kBottle, kSpikes, kKnight };
  void EmitFurniture(int which, int wide, int rows, float x, float z, float u, float v, float level);
  void EmitThing(bool rail, const std::vector<uint8_t> &on, int wide, int rows, uint8_t attr, float u, float v, float level, float high);  // high: 0 as usual
  float RoomGround(float fx, float fy) const;
  bool room_ = false;
  std::vector<Fire> fires_;
  int around_ = -1;     // cell with the pattern beyond the walls
  float around_h_ = 0;  // and its height at the bottom
  float lid_h_ = 0;     // height of the walls, where it lies too
  std::vector<uint8_t> open_;  // pixels at that height from which one looks into a room
  void EmitLid(const Hd2dScene &s, std::vector<std::vector<Vertex>> &rows);
  enum { kNoFloor = 9999 };
  std::vector<float> room_under_;            // height of the lower floor below a bridge, else kNoFloor
  std::vector<float> room_high_, room_low_;  // height of the floor at the northern and southern edge of each cell
  std::vector<uint8_t> room_step_;           // cells of steps between two floors
  std::vector<uint8_t> room_door_;           // 1: cells of doors, which lead through a wall, 3: of walls, 2: nothing one sees, 0: the room

  void Classify(const Hd2dScene &s);
  void SolveGround(const Hd2dScene &s);
  void Paint(const Hd2dScene &s);
  void FindCrests(std::vector<uint8_t> &known);
  void FollowGrooves(const std::vector<int> &cells, const std::function<bool(int, int)> &joined, const std::function<void()> &level_treads);
  void FindLips(const Hd2dScene &s);
  void RaiseBorderWall();
  void BuildPyramid(const Hd2dScene &s);
  void LevelRamps();
  void StraightenStairs();
  void FixCorners(const Hd2dScene &s);
  std::vector<uint8_t> depth_;    // see DepthAt
  std::vector<float> depth_edge_;
  std::vector<uint8_t> sky_;      // cells of clouds around the mountain
  void RaiseRims(const Hd2dScene &s);
  void BuildCastle(const Hd2dScene &s);
  // The Tower of Hera and Ganon's Tower, see towers.cpp.
  void FindTowers(const Hd2dScene &s);
  void LevelTowers(const Hd2dScene &s);
  void EmitTower(bool dark);
  bool dark_ = false;
  int tower_ = -1;                 // its first cell on this map or -1
  int tower_x_ = 0, tower_y_ = 0;  // upper left cell of its area
  float tower_low_ = 0;            // the ground around it
  bool tower_opens_ = false;       // it is just opening
  bool tower_open_ = false;        // Ganon's Tower: the way in is open
  std::vector<uint8_t> pyramid_;  // cells of the Pyramid of Power and of Hyrule Castle; 2: of its gate, with a way below, 3: nothing to be seen below a tower, 4: ground beside it as it is drawn
  int gate_ = -1;                 // upper left cell of that gate
  float gate_low_ = 0;            // height of the way
  void FindBanks(const Hd2dScene &s);
  void FindSlabs(const Hd2dScene &s);
  void FindThickets(const Hd2dScene &s);
  void RoundOff(const std::vector<int> &cells, const std::vector<uint8_t> &marked, const float *drops);
  bool Plate(const Hd2dScene &s, int i) const;
  void EmitBank(int x, int y, const Vertex *q);
  bool Bent(int x, int y, const Vertex *q);
  void BuildCanopyDomes();
  void MeasurePatches();
  void BuildColumn(int x);
  bool PlaceStone(int x, int bottom, int size, uint8_t shape);
  void FindProps(const Hd2dScene &s);
  void EmitProp(int x, int y, int shape);
  void EmitGrass(int x, int y, int quarter);
  void FindLitter(const Hd2dScene &s);
  void EmitLitter(int x, int y, int what);
  void FindMaze(const Hd2dScene &s);
  void EmitMaze(int x, int y);
  std::vector<uint8_t> maze_;     // 1: top of a hedge of the maze, 2: its front
  int maze_front_ = -1;           // a cell of front that also covers its sides
  void FindBigTrees(const Hd2dScene &s);
  enum TreeKind { kBigTree, kWoodTree, kStump, kHollowStump, kOpenTree };
  struct BigTree { int x, y, u, v; TreeKind kind; };  // upper left cell of its drawing, may lie outside of the map; the same in the texture
  bool InWoods(int i) const { return from_[i] >= 0 && from_[i] % 512 < 128 && from_[i] / 512 < 128; }
  void EmitBigTree(const BigTree &t);
public:
  struct Treetop { float x, y, g, radius, low, high; };  // the trunk on the map, its ground, and the crown above it
  bool TreeBefore(float x, float y, int dir, Treetop *out) const;  // the one that somebody at x, y runs into; dir: north, south, west, east
private:
  void EmitOpenTree(const BigTree &t);
  // A tree of the special areas: a trunk with the bark of the hollow log and a round crown made of drawn tufts of leaves.
  struct Crown { float x, z, size, lift; };  // place on the map, radius, height of its ground
  struct Cushion { int u, v, wide, top, low; };
  struct CrownArt {
    int bark_u, bark_v, high;  // where the bark begins in the texture, and its height
    int tone[5][2];            // one pixel of each green, from dark to light
    Cushion cushions[24];
  };
  void EmitCrown(const Crown &tree, const CrownArt &art);
  void FindForest(const Hd2dScene &s);
  void PaintLeaves(const uint8_t (&greens)[5]);
  std::vector<Foot> feet_;
  bool falls_ = false;            // the area is Zora's waterfall
  std::vector<uint8_t> forest_;   // cells of the woods at Zora's waterfall
  std::vector<Crown> crowns_;
  CrownArt crown_art_;
  float leaf_pitch_ = 0.7156f;  // of the camera that the painted leaves face
  bool leaves_ = false;         // there are some
  int hut_ = -1, plank_ = -1;   // the patch that is the roof of the witch's hut, and a cell of its planks
  // A hollow log to walk through: its left column, the first row of its bark and the row of its front rim.
  struct Log { int x, top, front, plain; bool closed; };  // plain: two rows without knots, closed: the far end is round, no way through
  void FindLogs(const Hd2dScene &s);
  void EmitLog(const Log &t, int row);
  std::vector<Log> logs_;
  void FindRuins(const Hd2dScene &s);
  void EmitRuin(int x, int y);
  std::vector<uint8_t> ruin_;      // burnt houses in the village of outcasts: 1 top of a wall, 2 its front, 3 shade on the floor, 4 the floor
  std::vector<int> ruin_floor_;    // the cell whose drawing the ground shows there, or -1 for the lawn
  int root_ground_ = -1;           // a pixel with the colour around the roots in the swamp of evil
  int ruin_side_ = -1;             // a cell with the plain front of such a wall
  void FindPorch(const Hd2dScene &s);
  void EmitPorch(int x, int y);
  int porch_ = -1;                // upper left cell of the wooden entrance at the foot of Death Mountain, or -1
  struct RibCage { int x, top, last; };  // first column, first and last row of its spine
  void FindRibs(const Hd2dScene &s);
  void EmitRibs(const RibCage &t, int row);
  std::vector<RibCage> rib_cages_;
  enum SkullKind { kSkullShut, kOpenSkull, kBeast, kOpenBeast };
  struct Skull { int x, y; SkullKind kind; int u, v, cells; };  // u, v: where its complete drawing is; rows of cells the beast covers
  void FindSkulls(const Hd2dScene &s);
  void EmitSkull(const Skull &t);
  std::vector<Skull> skulls_;
  std::vector<BigTree> trees_;
  std::vector<int> tree_cells_;
  std::vector<SpareCell> spare_;
  std::vector<std::array<uint8_t, 64>> painted_;  // colours of cells that no tile of the game shows
  std::vector<std::vector<Vertex>> pipes_;     // of the room that is being built, one list for each row
  bool StoneBorder(int x, int y) const;  // x, y: upper left cell of a square of 16 pixels
  void EmitStoneBorder(int x, int y);
  void EmitBox(float x1, float x2, float zb, float zf, float low, float high, float u1, float v1, float v2, float v3);
  void EmitStairwell(int x, int y);
  void EmitStone(int x, int y, int size);
  void PlaceObject(int x, int bottom, int faces, int top, bool card = false);
  void EmitGround(const Hd2dScene &s);
  std::map<int, int> side_walls_;  // corner of a front (its lowest cell) -> where the plain wall for its side lies in the texture
  const uint16_t *s_words_ = nullptr;  // only while it is built
  void FindSideWalls(const Hd2dScene &s);
  void EmitObjects();
  void FindEveningLights(const Hd2dScene &s);
  void Quad(const Vertex &a, const Vertex &b, const Vertex &c, const Vertex &d);

  int w_ = 0, h_ = 0;
  // A connected roof or tree top. All of it sits at one height, whatever the
  // single columns look like (doors, hedges and rounded corners differ).
  struct Patch { int wall_rows; float ground; int samples; };

  std::vector<Kind> kind_;
  std::vector<int> patch_;        // index into patches_ or -1
  std::vector<Patch> patches_;
  std::vector<uint8_t> attr_;
  std::vector<int32_t> from_;  // where in the overworld each cell comes from
  // Bridges are flat plates over whatever lies below them.
  struct Deck { int x0, y0, x1, y1; bool across; float start, end; int parapet; bool ropes; };  // cells on this map, the last one included; parapet: its last row or -1; across: leads from west to east
  std::vector<Deck> decks_;
  std::vector<int> deck_;         // index into decks_ or -1
  void EmitHangingBridge(const Hd2dScene &s, const Deck &d, int x, int y);
  float DeckHeight(const Deck &d, float x, float y) const;  // x, y: cells
  int BelowDeck(int x, int y) const;                        // cell whose texture goes on below it
  std::vector<uint8_t> rim_;      // 2: stone border along the upper edge of a cliff, 1: the lip of rock where a piece of it is missing
  std::vector<int> plains_;       // which plain a cell belongs to, for checks
  std::vector<float> cell_h_;     // ground height per cell
  std::vector<float> ground_;     // ground height per vertex
  static constexpr float kSink = 5;  // how far water lies below its shore
  static constexpr int kReach = 7;    // pixels from such a rim to where the ground is level
  std::vector<float> sea_;        // per vertex between water and a plain of the same level: height of the water
  std::vector<uint8_t> litter_;   // crystals and small stones on open ground, see FindLitter
  std::vector<uint8_t> grass_;    // high grass: 1 + which quarter of its block
  std::vector<int> blades_;       // and its first vertex
  std::vector<int> stone_at_, stone_first_, stone_end_, floor_first_;  // stone_at_: the first cell of the stone, bush or peg that stands on a cell. Its vertices are noted there, and of the floor of each cell, -1 for none
  std::vector<uint16_t> seen_words_;  // the map as it was given to Build
  std::vector<uint8_t> seen_attr_, seen_look_;
  std::vector<uint8_t> seen_rooms_;   // bytes of the rooms as they were given to Build
  std::vector<uint8_t> afloat_;   // objects that stand in the water
  std::vector<int> bank_;         // index into banks_ or -1
  std::vector<uint8_t> cone_;     // cells of a round cone, whose top has to stand over the middle of its foot
  std::vector<std::array<float, 81>> banks_;  // how far each corner of a cell's pixels lies below the plain
  std::vector<uint8_t> paint_;    // the drawing, one byte per pixel
  int sand_ = -1;                 // which of the 16 colours is bare ground
  std::vector<uint64_t> crest_;   // cells of rock: which pixels belong to a strip of ground along the upper edge
  std::vector<uint8_t> cut_;       // cells of rock that have nothing to do with the cell above them
  std::vector<uint8_t> shore_;     // cells drawn on the water that block the way like the rock above them
  struct Stage { int first, rows; float high; };  // a landing stage: its first cell, rows of the ladder above it, height
  std::vector<Stage> stages_;
  std::vector<int> ladder_;        // index into stages_ or -1
  void EmitFoot(int x, int y, const Stage &p);
  std::vector<int> stage_;         // index into stages_ or -1
  int abyss_ = -1;                 // a cell of the chasm that goes on beyond the lower border, or -1
  std::vector<uint8_t> step_;      // ledges with a drop below them that is not drawn
  std::vector<int> lip_;          // cells of rock: how many of the 64 pixels still show the plain above
  std::vector<uint8_t> inner_;    // per vertex: lies on a plain
  std::vector<float> top_;        // per vertex on such a cell of rock: height of the plain
  std::vector<float> cross_[2];   // which part of the grid line to the right of, below a vertex is ground
  std::vector<float> dome_;       // canopy bulge per vertex
  std::vector<Corners> corner_;   // object cells only
  std::vector<uint8_t> card_;     // cell belongs to a thin upright card that leans towards the camera
  std::vector<uint8_t> raised_;   // cell is part of a placed object
  std::vector<int> face_row_, face_count_;  // where the front wall below a cell is
  std::vector<int> fill_;         // cell whose texture is shown on the ground below an object
  std::vector<int> row_start_[kLayers];  // first vertex of each map row, plus the end
  // Objects with a shape of their own. The value stands at one cell of the object, kStonePart in the rest of it.
  enum Shape : uint8_t { kNoShape, kSmallStoneShape = 2, kBushShape = 3, kBigStoneShape = 4, kPost, kPeg, kPostWithRail, kSkull, kRail, kPot, kTable, kVane, kVaneWithBird, kLittleTree, kDarkLittleTree, kRockPile, kTrough, kGate, kStatue, kBall, kTurret, kPlinth, kHedge, kTopiary, kCactus, kSkeleton, kStoneHead, kTablet, kStonePile, kSign, kMooring, kMailbox, kGrave, kWell, kModel, kTower, kRoot, kStonePart = 0xff };
  std::vector<uint8_t> stone_;
  std::vector<std::pair<int, uint8_t>> props_;  // cells found by FindProps
  std::map<int, int> models_;     // which model stands at an upper left cell
  std::vector<int> plain_;        // cell whose upper left pixel is the colour of the ground below an object, or -1
  std::map<int, Spot> lintels_;  // found so far: map pixel -> place, y is kNothing if it is not drawn on any wall
  std::vector<Vertex> verts_;
  int x0_ = 0, y0_ = 0;
};

}  // namespace hd2d
