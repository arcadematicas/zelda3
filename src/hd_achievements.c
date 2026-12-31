#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

#include "types.h"
#include "variables.h"
#include "zelda_rtl.h"
#include "misc.h"
#include "hd2d/settings.h"
#include "hd_achievements.h"
#include "hd_achievements_data.h"
#include "rc_runtime.h"

void Hd2d_ShowAchievement(const char *title, int points);

#define kAchievementSave "saves/achievements.dat"
#define kAchievementMagic "ACH1"
#define kAchievementBits ((kHdAchievementCount + 7) / 8)

static rc_runtime_t *g_runtime;
static uint8_t g_unlocked[kAchievementBits];
static int g_unlocked_count;
static bool g_ready;
static bool g_debug;
static unsigned g_frames;
static int g_test_unlock = -1;  // with HD2D_RA_DEBUG, the index to fake an unlock

static bool IsUnlockedIndex(int index) {
  if (index < 0 || index >= (int)kHdAchievementCount)
    return false;
  return (g_unlocked[index >> 3] & (1u << (index & 7))) != 0;
}

static void SetUnlockedIndex(int index) {
  if (index < 0 || index >= (int)kHdAchievementCount)
    return;
  uint8_t mask = (uint8_t)(1u << (index & 7));
  if (g_unlocked[index >> 3] & mask)
    return;
  g_unlocked[index >> 3] |= mask;
  g_unlocked_count++;
}

static int FindIndexById(uint32_t id) {
  for (int i = 0; i < (int)kHdAchievementCount; i++) {
    if (kHdAchievementDefs[i].id == id)
      return i;
  }
  return -1;
}

static void LoadProgress(void) {
  FILE *f = fopen(kAchievementSave, "rb");
  if (!f)
    return;

  char magic[4];
  uint8_t bits[kAchievementBits];
  bool ok = fread(magic, 1, sizeof(magic), f) == sizeof(magic) &&
            memcmp(magic, kAchievementMagic, sizeof(magic)) == 0 &&
            fread(bits, 1, sizeof(bits), f) == sizeof(bits);
  fclose(f);
  if (!ok)
    return;

  memcpy(g_unlocked, bits, sizeof(g_unlocked));
  g_unlocked_count = 0;
  for (int i = 0; i < (int)kHdAchievementCount; i++) {
    if (IsUnlockedIndex(i))
      g_unlocked_count++;
  }
}

static void SaveProgress(void) {
  FILE *f = fopen(kAchievementSave, "wb");
  if (!f)
    return;
  fwrite(kAchievementMagic, 1, 4, f);
  fwrite(g_unlocked, 1, sizeof(g_unlocked), f);
  fclose(f);
}

// rcheevos asks for the SNES native memory. In this port the 128 KB WRAM is
// g_ram (0x000000-0x01FFFF) and the 8 KB cartridge RAM is g_zenv.sram
// (0x020000-0x09FFFF in the rcheevos SNES map). Also accept the 0x7E/0x7F
// WRAM mirrors used by some conditions.
static uint32_t ReadMemory(uint32_t address, uint8_t *buffer, uint32_t num_bytes, void *ud) {
  (void)ud;
  if (num_bytes == 0)
    return 0;

  if (address >= 0x7E0000u && address < 0x800000u)
    address &= 0x1FFFFu;

  if (address < 0x20000u && num_bytes <= 0x20000u - address) {
    memcpy(buffer, g_ram + address, num_bytes);
    return num_bytes;
  }

  if (g_zenv.sram && address >= 0x20000u && address < 0x22000u) {
    uint32_t offset = address - 0x20000u;
    if (num_bytes <= 0x2000u - offset) {
      memcpy(buffer, g_zenv.sram + offset, num_bytes);
      return num_bytes;
    }
  }

  memset(buffer, 0, num_bytes);
  return 0;
}

static void OnRuntimeEvent(const rc_runtime_event_t *ev) {
  if (ev->type != RC_RUNTIME_EVENT_ACHIEVEMENT_TRIGGERED)
    return;

  int index = FindIndexById(ev->id);
  if (index < 0 || IsUnlockedIndex(index))
    return;

  SetUnlockedIndex(index);
  SaveProgress();

  const char *title = kHdAchievementDefs[index].title;
  if (g_debug)
    fprintf(stderr, "HdAchievements: DEBUG unlock id=%u frames=%u title=%s\n", ev->id, g_frames, title);
  Hd2d_ShowAchievement(title, kHdAchievementDefs[index].points);
  sound_effect_1 = Link_CalculateSfxPan() | 0x1b;
  fprintf(stderr, "HdAchievements: unlocked %u (%s)\n", ev->id, title);
}

void HdAchievements_Init(void) {
  if (g_ready)
    return;
  g_debug = getenv("HD2D_RA_DEBUG") != NULL;
  if (g_debug) {
    const char *test = getenv("HD2D_RA_TEST_UNLOCK");
    if (test) g_test_unlock = atoi(test);  // to try the toast without playing
  }

  LoadProgress();

  g_runtime = rc_runtime_alloc();
  if (!g_runtime) {
    fprintf(stderr, "HdAchievements: no se pudo crear el runtime\n");
    return;
  }

  int failed = 0;
  for (int i = 0; i < (int)kHdAchievementCount; i++) {
    if (rc_runtime_activate_achievement(g_runtime, kHdAchievementDefs[i].id,
                                       kHdAchievementDefs[i].memaddr, NULL, 0) != RC_OK) {
      fprintf(stderr, "HdAchievements: definicion invalida %u (%s)\n",
              kHdAchievementDefs[i].id, kHdAchievementDefs[i].title);
      failed++;
    }
  }

  g_ready = true;
  fprintf(stderr, "HdAchievements: %d definiciones, %d activadas, %d ya desbloqueadas\n",
          (int)kHdAchievementCount, (int)kHdAchievementCount - failed, g_unlocked_count);
  if (g_debug)
    fprintf(stderr, "HdAchievements: DEBUG init pref=%d sram=%p g_ram=%p\n", g_hd2d_prefs.achievements, (void *)g_zenv.sram, (void *)g_ram);
}

void HdAchievements_OnFrame(void) {
  if (!g_ready || !g_runtime)
    return;
  if (!g_hd2d_prefs.achievements)
    return;
  g_frames++;
  // With HD2D_RA_DEBUG and HD2D_RA_TEST_UNLOCK, a fake unlock once, to try the
  // toast and the save without playing.
  if (g_debug && g_test_unlock >= 0 && g_test_unlock < (int)kHdAchievementCount && g_frames == 45) {
    rc_runtime_event_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = RC_RUNTIME_EVENT_ACHIEVEMENT_TRIGGERED;
    ev.id = kHdAchievementDefs[g_test_unlock].id;
    OnRuntimeEvent(&ev);
  }
  rc_runtime_do_frame(g_runtime, OnRuntimeEvent, ReadMemory, NULL, NULL);
  if (g_debug && (g_frames == 1 || g_frames % 120 == 0)) {
    uint8_t aa1[4], f359, f34a, d40c, d010, d0a0;
    uint32_t got = ReadMemory(0x000aa1, aa1, 4, NULL);
    ReadMemory(0x00f359, &f359, 1, NULL);
    ReadMemory(0x00f34a, &f34a, 1, NULL);
    ReadMemory(0x00040c, &d40c, 1, NULL);
    ReadMemory(0x000010, &d010, 1, NULL);
    ReadMemory(0x0000a0, &d0a0, 1, NULL);
    fprintf(stderr, "HdAchievements: DEBUG frames=%u unlocked=%d peek aa1=%u:%02X%02X%02X%02X f359=%u f34a=%u 40c=%u 10=%u a0=%u\n",
            g_frames, g_unlocked_count, got, aa1[0], aa1[1], aa1[2], aa1[3], f359, f34a, d40c, d010, d0a0);
  }
}

int HdAchievements_Count(void) {
  return (int)kHdAchievementCount;
}

int HdAchievements_UnlockedCount(void) {
  return g_unlocked_count;
}

bool HdAchievements_IsUnlocked(int index) {
  return IsUnlockedIndex(index);
}

const char *HdAchievements_Title(int index) {
  if (index < 0 || index >= (int)kHdAchievementCount)
    return "";
  return kHdAchievementDefs[index].title;
}

const char *HdAchievements_Description(int index) {
  if (index < 0 || index >= (int)kHdAchievementCount)
    return "";
  return kHdAchievementDefs[index].description;
}

int HdAchievements_Points(int index) {
  if (index < 0 || index >= (int)kHdAchievementCount)
    return 0;
  return kHdAchievementDefs[index].points;
}
