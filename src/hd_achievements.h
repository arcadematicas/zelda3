// Logros locales de RetroAchievements (definiciones de ALTTP, game 355).
#ifndef ZELDA3_HD_ACHIEVEMENTS_H_
#define ZELDA3_HD_ACHIEVEMENTS_H_

#include <stdbool.h>

// Carga el progreso guardado y activa las definiciones en rcheevos.
void HdAchievements_Init(void);
// Evalúa los logros contra la RAM del juego. Llamar una vez por frame.
void HdAchievements_OnFrame(void);

int HdAchievements_Count(void);
int HdAchievements_UnlockedCount(void);
bool HdAchievements_IsUnlocked(int index);
const char *HdAchievements_Title(int index);
const char *HdAchievements_Description(int index);
int HdAchievements_Points(int index);

#endif  // ZELDA3_HD_ACHIEVEMENTS_H_
