// Pictures of the game that show no place on the map: the title, the choice of a saved game, the
// room of the Triforce, the world map. Their layers are taken out one by one and set up in space.
#ifndef HD2D_STAGE_H_
#define HD2D_STAGE_H_

#include "scene.h"

#ifdef __cplusplus
extern "C" {
#endif

enum { kHd2dStage_None, kHd2dStage_Title, kHd2dStage_Menu, kHd2dStage_Triforce, kHd2dStage_Map, kHd2dStage_Floors };  // Floors: the map of a dungeon
enum { kHd2dLayer_Bg1, kHd2dLayer_Bg2, kHd2dLayer_Bg3, kHd2dLayer_Figures, kHd2dLayers };

typedef struct Hd2dGold {     // a piece of the Triforce, a solid body
  float x, y;                 // its middle in the 2D picture
  float turn, tilt;           // in radians
  float far;                  // 0 close to 1 far away
  bool mirrored;
} Hd2dGold;

typedef struct Hd2dMarker { float x, y; int size; uint32_t px[256]; } Hd2dMarker;

typedef struct Hd2dStage {
  int kind;
  bool shown[kHd2dLayers];    // Floors has only the first, the whole picture
  uint32_t px[kHd2dLayers][256 * 224];  // RGBA, 0 where nothing is drawn
  bool over;                  // the title: parts of its writing cover the sword, so it sticks in the Z
  uint32_t front[256 * 224];  // these parts
  float brightness;
  int num_gold;
  Hd2dGold gold[4];
  bool names;                 // the names in the credits
  bool land;                  // behind the picture lies the land
  // The map of the world, 512 x 512 pixels, and what it shows there
  const uint16_t *map_vram, *cgram;
  bool seasons;               // it is that of the light world, and the story has got beyond its first night
  float map_x, map_y, map_near;  // the middle of the view, and 0: all of it to 1: close
  int num_markers;
  Hd2dMarker markers[17];
} Hd2dStage;

const Hd2dStage *Hd2dStage_Capture(void);
bool Hd2dStage_Floors(void);              // the map of a dungeon is open: its pictures lie where those of the room were
Hd2dScene *Hd2dScene_Land(float time);    // the land around the castle, for behind the title
void Hd2dStage_Marker(int slot, uint8_t big, uint8_t flags, uint8_t ch);  // the game marks a place on the map: link_x_coord_spexit, link_y_coord_spexit

#ifdef __cplusplus
}
#endif
#endif
