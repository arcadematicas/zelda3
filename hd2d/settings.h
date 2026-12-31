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
  int menu_language;  // kMenu_*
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
  int see_link;     // what stands before Link opens around him; else it simply hides him, as in the original
  int figure;       // how Link looks in a new file, LinkFigures_Id: 0 as in the original
  int figure_of[3];  // and in each of the three files
  int tracks;       // footprints: 1 on sand, 2 on grass too
  int lawn;         // the plain green ground is short grass: 1 a little, 2 dense
  int sand;         // the paths and the desert have grains and small stones: 1 a little, 2 more
  int clock;        // the time beside the counters: 1 that of the game, 2 the real one
  int season;       // see clock.h: 0 none, 1 to 4 always this one, 5 that of the date, 6 one after the other
  int year;         // how long a year is then, one of kYearMinutes
  int game_language;  // see language.h, -1: nothing chosen yet
  int effects_off;  // a bit for each part of the effects, see hd2d.h
  // Showers, see weather.cpp
  int weather, weather_often;   // often: 1 rare to 3, 4 always
  int rain;         // 0 as the season wants it, 1 light, 2 usual, 3 heavy
  int weather_dark; // 0 not at all, to 3
  int weather_wind, lightning, thunder, rain_sound, puddles;
  int vsync;        // wait for the screen with each picture, so that none is torn
  int seamless;     // the overworld is one map, see seamless.h
  int wall_less;    // of the walls in the rooms of the height map, in degrees less than the usual 60
  int window_h;     // of a 16:9 window in pixels, chosen in the menu; 0: as zelda3.ini has it
  int rules_set, rules_on;  // switches of [Features] chosen in the menu, and their state; the others are as zelda3.ini has them
  int wall_steep;   // in rooms: the walls close in upwards, in steps of 5 % of the size at their top; less than 0: they open
  int room_lens;    // in rooms: the camera is further away with a longer lens, 0 as outside, each step half as far again
  int achievements; // local RetroAchievements evaluation
  int aspect;       // 0 4:3, 1 16:9, 2 16:10, 3 18:9
  int high_refresh; // draw at the refresh rate of the screen above 60 Hz
  int item_on_x, item_on_lr; // the X key, and the L and R keys, can be given items in the item menu
  int extended_inventory;    // the inventory of 6 columns with 24 items, instead of the 5 of 20
  // Cheats, all off to start (see hd_cheats.c): the key ones work only when on
  int cheat_life;    // Link does not lose hearts
  int cheat_onehit;  // any hit kills the enemy
  int cheat_magic, cheat_bombs, cheat_arrows, cheat_rupees;  // always full
  int cheat_clip;    // walk through walls (key Ctrl+E)
  int cheat_kill;    // the Ctrl+K key kills Link
  int cheat_refill;  // the W key fills hearts, magic, bombs, arrows and rupees
  int cheat_key;     // the O key gives a key
} Hd2dPrefs;
enum { kHd2dAngle_Usual = 41, kHd2dAngle_Least = 40, kHd2dAngle_Most = 55 };
enum { kHd2dWall_Least = 45, kHd2dWall_Most = 60 };  // the wall height, as the degrees their drawn 45 are raised to
enum { kHd2dSteep_Least = -3, kHd2dSteep_Most = 4, kHd2dLens_Most = 4 };
// What the camera page starts with: angle and wall height in degrees, the straight camera in steps.
enum { kHd2dAngle_Start = 55, kHd2dWall_Start = 52, kHd2dLens_Start = 2 };
extern Hd2dPrefs g_hd2d_prefs;

void Hd2dSettings_Load(void);    // after the configuration file, before the sound starts
void Hd2dSettings_Save(void);
int Hd2dSettings_Tracks(void);   // how many tracks of own music there are
void Hd2dSettings_MusicAgain(void);  // before the sound starts: other music may be there now
void Hd2dSettings_Ask(void);     // opens as soon as the picture is not black, or closes
bool Hd2dSettings_Open(void);    // the game stands still
// `key`: the SDL key, 0 for a controller. `cmd`: what it does in the game.
void Hd2dSettings_Key(int key, int cmd);
bool Hd2dSettings_WantsButton(void);    // waiting for the controller button of a control
void Hd2dSettings_Button(int button);   // that button
void Hd2dSettings_Draw(unsigned *pixels, int width, int height, int red_shift);
// main.c: the size of the window in pixels (false in full screen), and the next larger or smaller of the usual ones
bool Hd2dWindow_Size(int *w, int *h);
void Hd2dWindow_Step(int by);
void Hd2dAspect_Apply(void);     // main.c: sends the chosen aspect ratio to the PPU and the window
void Hd2dHighRefresh_Reset(void); // main.c: drops the accumulated time after a pause or a setting change
#ifdef __cplusplus
}
#endif