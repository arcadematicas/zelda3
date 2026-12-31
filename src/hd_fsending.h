// The scenes the GBA version adds to the ending after the Palace of the Four
// Swords (hd_fsending.c): the eight dungeons of the Dark World and the
// Pyramid, then their nine bosses, before the credits of the SNES. They are
// scenes 0x14-0x25 of the ending engine (ending.c), steps 0x28-0x4B
#ifndef ZELDA3_HD_FSENDING_H_
#define ZELDA3_HD_FSENDING_H_

#include "types.h"

enum {
  kFsEnding_FirstScene = 0x14,
  kFsEnding_Scenes = 18,
  kFsEnding_FirstStep = 0x28,                          // first scene loading
  kFsEnding_CreditsStep = 0x28 + 2 * kFsEnding_Scenes, // 0x4C: the SNES credits
  kFsEnding_FirstEntrance = 0x98,                      // the nine boss rooms
};

// Scene k (step >> 1) is one of the palace's
bool FsEnding_IsScene(int k);
// Steps 0x28-0x4B of module 0x1A (the palace scenes, not the credits after them)
bool FsEnding_InScenes(void);
// Kiki in the scene of the Palace of Darkness: he throws up rupees
void FsEnding_KikiRupees(int k);
// Step of the ending is a scene being shown (odd) or loaded (even), SNES or
// palace (not the credits)
bool Credits_StepIsScene(int step);
bool Credits_SceneIndoors(int step);

// The tables of the ending for scene k >= kFsEnding_FirstScene
uint16 FsEnding_Tab1(int k);
uint8 FsEnding_SpritePack(int k);
uint8 FsEnding_SpritePal(int k);
uint16 FsEnding_TargetScrollY(int k);
uint16 FsEnding_TargetScrollX(int k);
int8 FsEnding_Yvel(int k);
int8 FsEnding_Xvel(int k);
uint16 FsEnding_Duration(int k);

// LoadOverworldFromDungeon: the exits 0x1800-0x1810 of the outdoor scenes.
// True if handled
bool FsEnding_LoadExit(void);
// Dungeon_LoadEntrance: the entrances 0x98-0xA0 of the boss scenes
bool FsEnding_LoadEntrance(int i);
// Credits_LoadScene_Dungeon: around the drawing of the room of scene k, and
// its color math after it
void FsEnding_BeforeRoom(int k);
void FsEnding_AfterRoom(int k);
// Credits_LoadScene_Dungeon: after the palettes of the room of scene k
void FsEnding_AfterPalettes(int k);
// Credits_PrepAndLoadSprites and the drawing step of scene k
void FsEnding_PrepSprites(int k);
void FsEnding_RunScene(int k);
// The volume of a sound of sprite k, of 128: while the palace scenes run their
// characters, as the GBA from where k is on its screen (0 far off it);
// otherwise 128
int FsEnding_SfxVolume(int k);
// GBA volume (0-128) at place v of a screen of size n
int SfxFadeOut(int v, int n);

// The end of the fight in room 0x8A: into the ending, at its first scene
void FsEnding_Start(void);

#endif  // ZELDA3_HD_FSENDING_H_
