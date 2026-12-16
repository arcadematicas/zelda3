// 3:2 as on the GBA and 16:10 for the Steam Deck: the game shows 240 x 160 or
// 320 x 200 pixels of its frame, drawn larger, with texts and menus at their
// usual size over them
#ifndef ZELDA3_HD_VIEW_H_
#define ZELDA3_HD_VIEW_H_

#include "types.h"
#include "snes/ppu.h"

// The part of the game's frame shown in this draw (zelda_rtl.c): chosen before
// the PPU draws, which then keeps BG3 (HUD, texts, menus) out of the frame
void HdView_BeforeRender(Ppu *ppu, int width, int height);
// bri: brightness (0-15) the finished frame is dimmed to after the PPU
void HdView_AfterRender(Ppu *ppu, int bri);
bool HdView_Active(void);

// Around HdMenu_Draw (main.c). Begin turns pixels into the picture of the
// window (the shown part enlarged, BG3 over it), where HUD and menus are then
// drawn; End takes from it what they drew (HdView_Ui) and puts the game's
// frame back in pixels
void HdView_BeginUi(uint8 *pixels, int pitch);
void HdView_EndUi(uint8 *pixels, int pitch);
// Between Begin and End: the game's frame and the enlarged picture without
// the interface, which get the darkening and blur of the game too
uint8 *HdView_Scene(int *pitch);
uint8 *HdView_Base(int *pitch);

// Point of the window's picture -> point of the game's frame under it
void HdView_ToScene(int *x, int *y);
// Shown part of the frame
void HdView_Rect(int *x, int *y, int *w, int *h);
// Its pixels, packed (OpenGL); NULL when the whole frame is shown
const uint32 *HdView_Crop(const uint8 *pixels, int pitch);
// What HUD and menus drew, premultiplied, as large as the frame
const uint32 *HdView_Ui(void);
// The window's picture with everything drawn (for the sharp text)
const uint32 *HdView_Frame(void);

#endif  // ZELDA3_HD_VIEW_H_
