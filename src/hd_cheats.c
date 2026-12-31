// Cheats chosen in the settings menu, see hd_cheats.h
#include "hd_cheats.h"
#include "hd2d/settings.h"
#include "variables.h"

static bool g_kill_pending;
// values at the start of the frame and the game module at that moment
static uint8 g_magic, g_bombs, g_arrows, g_module;
static uint16 g_rupees;

// The game is played: overworld, dungeon, menu and dialogues. Outside of it
// (title, file choice, loads, death) the values change for real and are not
// touched
static bool InGame(uint8 m) {
  return m == 7 || m == 9 || m == 14;
}

void Cheats_BeforeFrame(void) {
  g_module = main_module_index;
  g_magic = link_magic_power;
  g_bombs = link_item_bombs;
  g_arrows = link_num_arrows;
  g_rupees = link_rupees_goal;
}

static void Restore(uint8 *p, uint8 before) {
  if (*p < before)
    *p = before;
}

void Cheats_AfterFrame(void) {
  if (!InGame(main_module_index))
    g_kill_pending = false;
  // walk through walls off: it does not stay on from a quick save of before
  if (!g_hd2d_prefs.cheat_clip && cheatWalkThroughWalls)
    cheatWalkThroughWalls = 0;
  if (!InGame(g_module) || !InGame(main_module_index))
    return;
  if (g_hd2d_prefs.cheat_magic)
    Restore(&link_magic_power, g_magic);
  if (g_hd2d_prefs.cheat_bombs)
    Restore(&link_item_bombs, g_bombs);
  if (g_hd2d_prefs.cheat_arrows)
    Restore(&link_num_arrows, g_arrows);
  if (g_hd2d_prefs.cheat_rupees && link_rupees_goal < g_rupees)
    link_rupees_goal = g_rupees;
}

void Cheats_RequestKill(void) {
  if (g_hd2d_prefs.cheat_kill && InGame(main_module_index))
    g_kill_pending = true;
}

bool Cheats_TakeKill(void) {
  if (!g_kill_pending || link_health_current == 0)
    return false;
  g_kill_pending = false;
  return true;
}

bool Cheats_InfiniteLife(void) {
  return g_hd2d_prefs.cheat_life;
}

bool Cheats_OneHitKill(void) {
  return g_hd2d_prefs.cheat_onehit;
}