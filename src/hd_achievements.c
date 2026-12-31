#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

#include "types.h"
#include "variables.h"
#include "zelda_rtl.h"
#include "hd2d/settings.h"
#include "hd_achievements.h"
#include "hd_achievements_data.h"
#include "rc_runtime.h"

void Hd2d_ShowText(const char *text);

#define kAchievementSave "saves/achievements.dat"
#define kAchievementMagic "ACH1"
#define kAchievementBits ((kHdAchievementCount + 7) / 8)

static rc_runtime_t *g_runtime;
static uint8_t g_unlocked[kAchievementBits];
static int g_unlocked_count;
static bool g_ready;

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

  char buf[48];
  const char *title = kHdAchievementDefs[index].title;
  int n = 0;
  const char *prefix = "LOGRO: ";
  for (int i = 0; prefix[i] && n < (int)sizeof(buf) - 1; i++)
    buf[n++] = prefix[i];
  for (int i = 0; title[i] && n < (int)sizeof(buf) - 1; i++) {
    char c = title[i];
    if (c >= 'a' && c <= 'z') c = c - 'a' + 'A';
    if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ' || c == ':' || c == '-' || c == '\'' || c == '!' || c == '.' || c == '?')
      buf[n++] = c;
    else
      buf[n++] = ' ';
  }
  buf[n] = 0;
  Hd2d_ShowText(buf);
  fprintf(stderr, "HdAchievements: unlocked %u (%s)\n", ev->id, title);
}

void HdAchievements_Init(void) {
  if (g_ready)
    return;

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
}

void HdAchievements_OnFrame(void) {
  if (!g_ready || !g_runtime)
    return;
  if (!g_hd2d_prefs.achievements)
    return;
  rc_runtime_do_frame(g_runtime, OnRuntimeEvent, ReadMemory, NULL, NULL);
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
