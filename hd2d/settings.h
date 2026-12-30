#pragma once
#include <stdbool.h>
// The settings inside the game (key Esc, or the left stick pressed). They are kept in saves/hd2d_settings.txt.
#ifdef __cplusplus
extern "C" {
#endif
typedef struct Hd2dPrefs {
  int camera;       // closer to a boss, shaking
  int soft;         // the camera follows a little later
  int rumble, place_sound, own_music, item_switch;
  int fullscreen;   // 1 full screen, 2 a window without a frame as large as the screen
  int volume;       // 0 to 128
  int german;
  int sharp;        // of the 3D picture in percent, less is faster
  // Filters like those of the old emulators, see filters.h
  int refine;       // 1 interpolation, 2 bilinear, 3 2xSaI, 4 Super Eagle, 5 Super 2xSaI, 6 to 8 HQ2X to HQ4X
  int tv;           // 1 composite, 2 S-video, 3 RGB, 4 black and white
  int scan;         // dark lines: 1 25 %, 2 50 %, 3 black
  int grey;
  int tune[5];      // of the television, -10 to 10: colour, tint, contrast, brightness, sharpness
  int tube;         // the glass of an old television: 1 flat, 2 bent, 3 bent a lot
  int tube_old;     // with it: the picture is 4:3
  int tube_fine;    // with it: weaker spots and lines
  int angle;        // of the camera, in degrees more than the usual 41
  int game_language;  // see language.h, -1: nothing chosen yet
  int effects_off;  // a bit for each part of the effects, see hd2d.h
  int vsync;        // wait for the screen with each picture, so that none is torn
  int seamless;     // the overworld is one map, see seamless.h
  int wall_less;    // of the walls in the rooms of the height map, in degrees less than the usual 60
} Hd2dPrefs;
enum { kHd2dAngle_Usual = 41, kHd2dAngle_Least = 40, kHd2dAngle_Most = 55 };
enum { kHd2dWall_Least = 45, kHd2dWall_Most = 60 };
extern Hd2dPrefs g_hd2d_prefs;

void Hd2dSettings_Load(void);    // after the configuration file, before the sound starts
void Hd2dSettings_Save(void);
void Hd2dSettings_Ask(void);     // opens as soon as the picture is not black, or closes
bool Hd2dSettings_Open(void);    // the game stands still
// `key`: the SDL key, 0 for a controller. `cmd`: what it does in the game.
void Hd2dSettings_Key(int key, int cmd);
void Hd2dSettings_Draw(unsigned *pixels, int width, int height, int red_shift);
#ifdef __cplusplus
}
#endif
