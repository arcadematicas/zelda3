// Snapshot of everything the HD-2D renderer needs from the running game.
// Drawing only reads game RAM, VRAM and OAM. The one thing the 3D view changes in the game: an
// enemy that gets too far away for the game stays where it is, instead of going back to its start.
#ifndef HD2D_SCENE_H_
#define HD2D_SCENE_H_

#include "hd2d/seamless.h"
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
  kHd2dMargin = 48,                       // 8x8 cells of neighbouring areas around the loaded one
  kHd2dMaxCells = 128 + 2 * kHd2dMargin,
  kHd2dMaxParts = 768,
  kHd2dMaxStones = 32,
  kHd2dCrown = 32,  // the number of its drawing, after those of the stones
  kHd2dMaxLights = 32,
};

// Collision types of our own, for drawings the game's types say too little about
enum { kHd2dAttr_Stairwell = 0xf0, kHd2dAttr_StairwellPart = 0xf1,  // upper left cell, the other 15
       kHd2dAttr_Rock = 0xe5,   // inside: the top of a block of rock
       kHd2dAttr_Prop = 0xf2 };  // belongs to an object with a shape of its own

// Who drew a sprite part
enum { kHd2dOwner_None, kHd2dOwner_Link, kHd2dOwner_Sprite, kHd2dOwner_Ancilla, kHd2dOwner_Follower, kHd2dOwner_Garnish, kHd2dOwner_Story };  // Story: a figure of the story before the title

// One hardware sprite (8x8 or 16x16), already placed in world coordinates.
#define kHd2dCrystalTile(col, row) (0x80 + ((row) & 3) * 16 + (col) + ((row) >> 2) * 8)  // the tiles of a crystal

typedef struct Hd2dPart {
  float x, y;       // top left, in overworld pixels
  float base_y;     // overworld y of the spot on the ground this part stands on
  float foot_x;     // centre of the whole figure, used to look up the ground height
  float foot_y;     // the same for all parts of a figure, so that they stay together
  float level_x, level_y;  // where to look up its height instead if level_x >= 0
  float cover_y;    // if not 0: it covers other figures as if it stood there
  bool wide;        // one of the figures that lie over each other, they cast no shadows on one another
  bool flat;        // not in the world, but on the screen like the texts: x, y as in the 2D picture
  bool below;       // it is on the lower floor, below the bridges
  bool in_air;      // on Link while he jumps, see Hd2dJump
  uint16_t addr;    // vram word address of the first tile
  uint8_t tile, palette, size;
  bool flip_x, flip_y;
  bool lies;        // a crack in the ground: it follows the land it lies on
  bool ghost;       // a fairy that appears or vanishes: her colours are added to what is behind her
  float shade;      // not 0: a dark copy of a weapon where it just flew, so dense. Only the trail pass draws it
  bool glows;       // fire and lightning: no shadow falls on it and it casts none, and no rock behind it swallows it
  bool spark;       // light itself, like the stars around a charged sword: casts no shadow, otherwise like any figure
  float whirl_x, whirl_y, whirl;  // a whirl lies on the water: its middle on the map and its radius, 0 for everything else
  int order;        // lower is drawn in front
  int figure;       // the same number for all parts of a figure, -1: belongs to none
  int hidden;       // this many rows at the top are covered by something
  int stone;        // >= 0: not a figure, but a piece of the drawing of this stone
  int stone_x, stone_y;  // where in that drawing
  bool ring;        // one half of the ring of water around the feet, which is drawn round
  uint8_t leafy;    // 1 leaves, 2 high grass, 3 an apple: they take the colours of the season
  bool old;         // came along from the last area, whose tiles and colours it still needs
  int sheet;        // not 0: it stands in a neighbouring area and is drawn with sheets[sheet - 1]
} Hd2dPart;

// Something that shines: fire, lightning, magic. The torches of a room are found by Terrain.
typedef struct Hd2dLight {
  float x, y;       // the spot on the ground below it, on the map
  float height;     // above that ground
  float reach;      // in pixels
  float r, g, b;
  bool flickers;
  bool below;       // on the lower floor, like Hd2dPart
  int owner;        // not 0: an enemy or its shot, it may get real shadows
} Hd2dLight;

// A jump of Link. The game puts him on the row where he will land as soon as he takes off, and as
// high above it as that moves him. The heights of the ground there and here have nothing to do with that.
typedef struct Hd2dJump {
  bool on;
  int id;              // changes whenever he is moved like that
  float x, y;          // where his feet will land
  float left;          // how much of the fall is left, in any unit
} Hd2dJump;

// A stone or bush that is being carried or thrown, or that a crab hides under.
typedef struct Hd2dStone {
  float x, y;       // overworld position of the ground below its centre
  float height;     // of its foot above that ground
  int size;         // width in 8x8 cells: 2 or 4
  bool bush;        // not a stone
  float cover;      // hides figures that stand up to this far in front of it
  bool head;        // one of the moving stone heads in the desert; x, y: the north west corner of its drawing
  bool ball;        // a boulder that jumps down the mountain; x, y: the spot on the ground below it
  bool block;       // a square stone that is being pushed; x, y: the north west corner of its drawing
  bool bumper;      // a round bumper; x, y: the north west corner of its drawing
  bool spikes;      // a block with spikes; x, y: the north west corner of its drawing
  bool pot, sign;   // not a stone
  bool neck;        // a pot with an opening, not a skull
  bool skulls;      // nowhere itself: only the drawing for the skulls that lie where the pots of the rooms stand
  bool altar;       // the one in the chapel, which can be pushed aside; x, y: the north west corner of its drawing
  bool mantle;      // the hanging in the throne room that can be pushed aside, 48 x 32; x, y: the north west corner of its drawing
} Hd2dStone;

// Tiles and colours of an area. The neighbours of the loaded area often have others.
typedef struct Hd2dLook {
  uint16_t chars[1024 * 16];
  uint16_t colours[128];
  bool moves;                 // water and flowers are the ones that move in the loaded area
} Hd2dLook;
// The same for the figures of a neighbouring area: the second half of their tiles and all of their colours.
typedef struct Hd2dSheet {
  uint16_t tiles[0x1000];
  uint16_t colours[128];
} Hd2dSheet;
enum { kHd2dSheetAddr = 0x5000 };

enum { kHd2dMaxLooks = 64, kHd2dMovingTile = 448, kHd2dMovingTiles = 32 };

enum { kHd2dPipe_Mouth = 1, kHd2dMaxMouths = 16 };

// A room of 64 x 64 cells within the cells of the scene.
typedef struct Hd2dRoom {
  int x, y;              // its first cell
  int number;
  int group, group2;     // which of its parts are visible, see RoomPlan
  uint8_t low[64 * 64];  // cells of the lower floor
  uint16_t under[64 * 64];  // the drawing of the lower floor where it goes on below the upper one, as under a bridge. 0: it does not
  // Pipes to climb into. They are not part of words and attr, those hold the ground below them.
  uint8_t pipe[64 * 64];  // 0: none, kHd2dPipe_Mouth, else the game's number for the way it goes on
  int num_mouths;
  uint16_t mouths[kHd2dMaxMouths];  // upper left cell: x | y << 6 | way << 12, it opens to the 0 north, 1 south, 2 west, 3 east
  int num_bars;
  uint16_t bars[4];  // the iron bars in front of a cell, from the upper layer: left end of their upper beam, x | y << 6
} Hd2dRoom;

enum { kHd2dMood_None, kHd2dMood_WoodsFog, kHd2dMood_WoodsClear, kHd2dMood_Falls, kHd2dMood_Village, kHd2dMood_Graves, kHd2dMood_Chapel, kHd2dMood_Flute, kHd2dMood_Lake, kHd2dMood_Peak, kHd2dMood_DarkPeak, kHd2dMood_Meadow, kHd2dMood_Swamp, kHd2dMood_Desert,
       kHd2dMood_Skull, kHd2dMood_Outcasts, kHd2dMood_Pyramid, kHd2dMood_Mire, kHd2dMood_Ice, kHd2dMood_Dark,
       kHd2dMood_Palace, kHd2dMood_PalaceLast = kHd2dMood_Palace + 13,  // one for each dungeon, in the order of the game
       kHd2dMood_GroveFog, kHd2dMood_GroveClear };

// The great spells of the medallions. While one goes on the world gets dark, and a few strong lights throw real shadows
// of trees, houses and rocks.
enum { kHd2dSpell_None, kHd2dSpell_Fire, kHd2dSpell_Ice, kHd2dSpell_Quake, kHd2dKeys = 4, kHd2dMaxFires = 16 };
typedef struct Hd2dKey {
  bool on, jumps;  // jumps: it is a new light at each place, else it moves there
  float x, y, height, reach, r, g, b;
} Hd2dKey;
typedef struct Hd2dSpell {
  int kind, phase;
  float dark;  // 0..1
  Hd2dKey keys[kHd2dKeys];
  struct { bool on; float x, y; } fires[kHd2dMaxFires];  // where something burns or has just burst
} Hd2dSpell;

// What Link's weapons do. The place is the ground below, z the height above it.
enum { kHd2dShot_None, kHd2dShot_Bomb, kHd2dShot_BigBomb, kHd2dShot_Fire, kHd2dShot_FireHit, kHd2dShot_Ice, kHd2dShot_IceHit, kHd2dShot_Beam, kHd2dShot_BeamHit, kHd2dShot_Spin,
       kHd2dShot_Somaria, kHd2dShot_Bursts, kHd2dShot_Byrna, kHd2dShot_Clink, kHd2dShot_Arrow, kHd2dShot_Silver, kHd2dShot_ArrowHit, kHd2dShot_SilverHit,
       kHd2dShot_Powder, kHd2dShot_Hammer, kHd2dShot_Slash, kHd2dShots = 11 };
enum { kHd2dFoe_None, kHd2dFoe_Fire, kHd2dFoe_Magic, kHd2dFoe_Ice, kHd2dFoe_Blast };  // what enemies shoot
typedef struct Hd2dWeapons {
  struct { int kind; float x, y, z; } shots[kHd2dShots];  // the last one is the tip of the sword, y: row of the 2D picture
  struct { int kind; float x, y, z; uint32_t colour; } foes[16];
  struct { int count; float x, y, z; } hits[17];  // counts how often each enemy was hit. The last one: a blow against a shield
  float charge;            // how far the sword is charged, 0..1
  float x, y, z;           // its tip while it is
  uint32_t colour;         // of its light
  uint32_t charged;        // the same while it is charged and spins, bluer for the first two
  float mid_x, mid_y;      // what the spinning blade turns around
} Hd2dWeapons;

typedef struct Hd2dScene {
  bool valid;                 // false: this frame has no 3D view, show the 2D picture
  bool black;                 // it is loading: a black picture, neither 2D nor 3D
  float iris_px;              // not 0: that circle is this wide, in pixels of the original: the prayer in the desert
  float iris;                 // the circle around Link when he goes in or out, 0 closed to 1 open, -1: there is none
  int w, h;                   // size in 8x8 cells
  int x0, y0;                 // overworld pixel position of cell 0,0
  bool dark_world;
  bool story_night;           // the night of rain in which the story begins
  bool staged;                // the story before the game, the Triforce and the credits: always the usual camera
  bool falls;                 // Zora's waterfall: its woods stand like those of the clearing
  bool camp;                  // the camp under the bridge: built like a room
  bool grove;                 // the clearing of the Master Sword: 256 x 512 pixels, around it only woods
  uint8_t mood;               // what is in the air there, see effects.h
  bool indoors;               // a room of 64 x 64 cells in the middle of the map, see rooms.cpp
  Hd2dRoom rooms[3];  // the one Link is in, and the one before it or the neighbours behind open ways
  int num_rooms;
  uint16_t words[kHd2dMaxCells * kHd2dMaxCells];  // tilemap words
  uint8_t attr[kHd2dMaxCells * kHd2dMaxCells];    // collision type of each cell
  int32_t from[kHd2dMaxCells * kHd2dMaxCells];    // the cell of the 512 x 512 overworld each cell shows, -1 for other places
  uint8_t look[kHd2dMaxCells * kHd2dMaxCells];    // 0: as loaded in vram and cgram, else looks[look - 1]
  const uint16_t *old_figures, *old_colours;  // for these: tiles of the second half and all colours
  const uint16_t *full_colours;  // the same when nothing is faded out
  const Hd2dLook *looks;
  const Hd2dSheet *sheets;
  bool open_world;            // the areas have no borders, see seamless.h
  int num_views;              // then: what the camera does not show all the same, see Seamless_Views
  SeamlessView views[kSeamlessViews];
  uint32_t map_version;       // changes whenever words/attr/size/position change

  const uint16_t *vram;       // 0x8000 words
  const uint16_t *cgram;      // 256 colours
  const uint16_t *blocks;     // 4 tilemap words for each 16x16 block of the game
  uint16_t bg_tile_addr;
  uint16_t hud_tile_addr, hud_map_addr;
  bool hud_wide, hud_high, hud_on;
  int hud_x, hud_y;
  // The picture the game lays over everything: leaf shadows in the woods, fog, rain.
  bool cover_behind;          // it only shows where the map is empty: the land far below Death Mountain
  float sky_end;              // not 0: north of here it is the sky far behind the pyramid
  uint16_t cover_fixed;       // the colour where that picture is empty itself
  bool crossing;              // Link walks into the next area,
  int to_x0, to_y0, to_w;     // which will be x0, y0 and w then
  bool cover_stays;           // the drawing of that picture is just being exchanged, the old one is still shown
  bool cover_on, cover_half;  // half: mean value of both pictures, else their sum
  bool cover_dark;            // it is subtracted: the dark in caves
  bool dark;                  // a dark room: cover_fixed is taken off every colour, less with every lit torch
  bool lamp;                  // and Link's lamp is on. The game cuts its light out of the cover, here it is a real one.
  bool cover_figures;         // also over figures (those of palette 4 and up)
  uint16_t cover_tile_addr, cover_map_addr;
  bool cover_wide, cover_high;
  bool cover_water[1024];     // its tiles that are deep water: the flooded channels of a palace
  bool floor_moves;           // the floor slides under Link's feet. Its pattern of 32 x 32 pixels starts at this pixel of the map,
  int floor_u, floor_v, floor_x, floor_y;  // and this far has it come
  bool cover_cut;             // the water is just running in: only a part of it is there yet,
  uint8_t cover_from_x[224], cover_to_x[224];  // in each line of the 2D picture from here to there
  float night[3];             // taken off every colour: the dream at the beginning
  bool rain;                  // that picture is the rain: here real drops fall instead
  bool flame;                 // the lamp burns in front of Link, there:
  float flame_x, flame_y;
  int bump;                   // 1 + the direction in which Link just ran into something, 0 otherwise
  float shake_x, shake_y;     // the earth quakes: so many pixels is the picture moved
  bool gate_opens;            // Ganon's Tower: the halves of the gate slide apart, the stairs are not there yet
  float turtle;               // Turtle Rock: 0 its mouth is closed, 1 it has become an entrance
  bool nowhere;               // he has died: the land is gone, all is of one colour
  float nowhere_colour[3];
  bool warp;                  // the mirror takes him to the other world: the picture ripples and turns white, and in that white it is exchanged
  bool opens;                 // it is exchanged: the new world comes out of the white around Link
  float white, wave[30];      // 0..1, and how far each 8 lines of the 2D picture are moved to the side
  bool crystal;               // a maiden in her crystal: it is one of the figures. The game adds its colours to hers.
  float crystal_x, crystal_y; // its top left on the map, it is 64 x 64 pixels large
  int bg1_x, bg1_y;           // its place on the 2D picture
  int cover_x, cover_y;       // add this to a place of the overworld to get the one in that picture
  float brightness;           // 0..1

  float view_x, view_y;       // centre of the original camera, overworld pixels
  float focus_x, focus_y;     // Link's feet
  bool below;                 // he walks on the lower floor of a room, below its bridges
  bool room_scroll;           // walking between rooms through a doorway or an open passage
  bool in_mouth;              // he climbs into a pipe or out of it,
  bool caped;                 // he wears the magic cape
  uint8_t walks[16];          // which enemies and people go on their feet over the ground: 1 small, 2 like Link, 3 large
  float walks_x[16];          // the middle of them
  uint8_t breathes[16];       // whose breath one sees in the cold: 1 small, 2 like Link, 3 large
  uint8_t heading[17];         // where they look, and Link: 0 right, 1 left, 2 down, 3 up
  bool deep_in;               // so far that nothing of him shows any more
  bool in_pipe;               // he is on his way through a pipe, nobody sees him
  Hd2dJump jump;

  int num_parts;
  Hd2dPart parts[kHd2dMaxParts];
  int num_stones;
  Hd2dStone stones[kHd2dMaxStones];
  bool skulls;                // in the rooms of the dark world the pots that stand on the floor are shown as the skulls they are in Link's hands
  struct { bool on; float x, y, up; } crown;  // the loose one on the hollow tree of the lumberjacks: its middle on the ground, how high it hops
  int num_lights;
  Hd2dLight lights[kHd2dMaxLights];
  Hd2dSpell spell;
  Hd2dWeapons weapons;
  uint16_t own_vram[0x6000], own_colours[256];  // only for Hd2dScene_CaptureAhead
  struct { float power, x, y; } pendants[3];  // while the Master Sword is pulled: red, blue, green
} Hd2dScene;

// The next area is built beside the running game. The scene has to stay as it is until then.
void Hd2d_Prepare(const Hd2dScene *next);
bool Hd2d_Prepared(void);
void Hd2d_TakePrepared(uint32_t map_version, bool wait);
bool Hd2d_NoFade(void);  // the game may go on into the next area at once, its black picture is not shown

// Called around each entity's update so its hardware sprites can be attributed to it.
void Hd2d_BeginEntity(int owner, int index);
void Hd2d_EndEntity(void);
void Hd2d_KeepLink(int first);   // the cape is about to hide the 12 pieces of Link that begin there
void Hd2d_BeginFrame(void);
void Hd2d_BoulderStarts(int k);  // sprite k is a new boulder

// Enemies beyond the 2D picture. The 3D view sees further than the game cares for.
typedef struct Hd2dRect { float x0, y0, x1, y1; } Hd2dRect;
void Hd2dFar_SetView(const Hd2dRect *seen);   // what the camera sees of the map; NULL: no 3D view
void Hd2dFar_Forget(void);                    // another area or saved state
unsigned char Hd2d_Frozen(unsigned char tile);  // shallow water turns to ice in winter, all others stay
bool Hd2d_TreesBare(void);  // in winter: no apples and no bees come out of a tree
void Hd2dFar_ForgetAreas(void);
void Hd2dFar_Where(int area, int home, int *x, int *y);  // where Link has left it, if he has
bool Hd2dFar_Sees(int x, int y);                         // is this place of the overworld in the 3D picture?
void Hd2dFar_Drop(int area, int home);  // it has walked on into another area
void Hd2dFar_KeepArea(int area);              // he leaves it, they stay where they are
void Hd2dFar_EnterArea(int area);             // and there they are when he comes back
void Hd2dFar_Leave(int k, int home);          // the game drops sprite k, `home` is its place in the list of the area
bool Hd2dFar_Waits(int home);                 // it stands somewhere else, do not start it at home
void Hd2dFar_Ready(int k);                    // sprite k has been set up again
void Hd2dFar_WakeUp(void);                    // starts the ones that are close again or can be seen
bool Hd2dFar_Moves(int k);                    // sprite k can be seen, so it acts although it is outside of the 2D picture
bool Hd2dFar_MakeRoom(int last);              // frees one of the sprites 0..last for one close by

extern float g_hd2d_dev_zoom;  // for whole rooms in one picture: the camera is this much further away, and all parts of a room are visible
extern float g_hd2d_dev_hidden;  // for checks: how much of Link is hidden, 0..1. Below 0 nothing is measured
extern int g_hd2d_dev_tick;     // for films: the number of the picture instead of the clock, -1 for the clock
int Hd2dRoom_Group(const uint16_t *words, const uint8_t *attr, const uint8_t *low, int x, int y, int far);  // the part of a room at a cell, -1: none; 64 x 64 cells
void Hd2dRoom_GroupMap(const uint16_t *words, const uint8_t *attr, const uint8_t *low, int16_t *groups);  // the same for all 64 x 64 cells
// Barrels and shelves count as wall in the game. Marks those that stand in the room as things (2).
void Hd2dRoom_Furniture(const uint16_t *words, uint8_t *attr, int stride);
const Hd2dScene *Hd2dScene_Capture(void);
const Hd2dScene *Hd2dScene_CaptureArea(int screen, bool big);  // only the map, for checks
int Hd2dScene_Ahead(int areas[4]);
void Hd2dScene_CaptureAhead(Hd2dScene *s, int area);
bool Hd2dScene_Available(void);  // is there a 3D view for what the game shows now?

#ifdef __cplusplus
}
#endif
#endif
