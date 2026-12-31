#pragma once
#include <stdbool.h>
// Save states with pictures: what was on the screen when a slot was saved lies beside it as saves/save<slot>.ppm.
#ifdef __cplusplus
extern "C" {
#endif
enum { kHd2dStates = 10 };  // the slots of the keys F1 to F10

void Hd2dStates_Saved(int slot);              // a slot was written: the next picture on the screen is its picture
void Hd2dStates_Ask(bool save, int slot);     // from the menu
bool Hd2dStates_Take(bool *save, int *slot);  // main.c does what the menu asked for
// When a slot was saved, as "31.12. 14:05". False: it is empty.
bool Hd2dStates_Time(int slot, char *to, int size);

// The menu: forget the pictures that were placed, then place them again, in pixels of the menu.
void Hd2dStates_NoPlaces(void);
// Draws the picture of a slot into the menu. False: there is none.
bool Hd2dStates_Place(int slot, unsigned *pixels, int width, int x, int y, int w, int h, int red_shift);
// Before a picture is shown. It lies in px, py, pw, ph of the window (from above), and the pixel x, y of
// the menu at mx + x * sx, my + y * sy. The pictures of the menu are drawn again there, as sharp as they are.
void Hd2dStates_Frame(int window_h, int px, int py, int pw, int ph, float mx, float my, float sx, float sy);
#ifdef __cplusplus
}
#endif
