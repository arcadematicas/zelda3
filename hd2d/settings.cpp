#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <SDL.h>
#include "hd2d/clock.h"
#include "hd2d/hd2d.h"
#include "hd2d/language.h"
#include "hd2d/notice.h"
#include "hd2d/settings.h"
extern "C" {
#include "src/config.h"
#include "src/features.h"
#include "src/zelda_rtl.h"
#include "src/audio.h"
#include "src/variables.h"
#include "snes/ppu.h"
}

Hd2dPrefs g_hd2d_prefs = { 1, 1, 1, 1, 1, 1, 0, 128, 1, 100, 0, 0, 0, 0, {}, 0, 0, 0, 0, -1, 0, 1, 1 };

namespace {
#if defined(__APPLE__) && !defined(TRY_BORDERLESS)
const int kScreens = 2;  // the menu bar and the Dock would lie over such a window, and full screen already behaves like one
#else
const int kScreens = 3;
#endif
const char kFile[] = "saves/hd2d_settings.txt";
bool g_open, g_ask;
unsigned g_turned;           // when something was changed that shows in the picture: for a moment only a bar covers it
int g_row, g_page, g_wait = -1, g_taken;   // g_wait: the control that gets a new key

// Everything the menu can show. kPart and kTune are the first of a run.
enum Item {
  kToGraphics, kToSound, kToControls, kToLanguage, kDefaults, kQuit, kBack,
  kView, kFull, kVsync, kSharp, kFps, kToCamera, kToEffects, kToFilters,
  kAngle, kWallAngle, kCamera, kSoft, kSeamless,
  kAll, kGlow, kDay, kHour, kHeadLight, kHeadWeather, kHeadWorld, kHeadFight, kAllParts,
  kPart, kRefine = kPart + kHd2dFx_Count, kScan, kGrey, kToTube, kToTv, kFilterReset,
  kTube, kTubeShape, kTubeFine,
  kTv, kTune, kVolume = kTune + 5, kPlaces, kMusic,
  kToKeys, kItems, kRumble,
  kGame, kLanguage, kItemCount
};
// [ \ ] stand for the three letters with dots. The second pair says in one line of at most 37 letters what it does.
struct Entry { const char *name[2], *help[2]; };
const Entry kEntries[kItemCount] = {
  { { "GRAFIK...", "GRAPHICS..." } }, { { "TON...", "SOUND..." } }, { { "STEUERUNG...", "CONTROLS..." } }, { { "SPRACHE...", "LANGUAGE..." } },
  { { "ALLES ZUR]CKSETZEN", "RESET EVERYTHING" } }, { { "ZUR]CK ZUM SPIEL", "BACK TO THE GAME" } }, { { "ZUR]CK", "BACK" }, { "EINE SEITE ZUR]CK", "ONE PAGE BACK" } },
  { { "3D-ANSICHT", "3D VIEW" } }, { { "VOLLBILD", "FULL SCREEN" } }, { { "VSYNC", "VSYNC" } }, { { "3D-AUFL\\SUNG", "3D RESOLUTION" } }, { { "BILDRATE ZEIGEN", "SHOW FRAME RATE" } },
  { { "KAMERA...", "CAMERA..." } }, { { "EFFEKTE...", "EFFECTS..." } }, { { "BILDFILTER...", "PICTURE FILTERS..." } },
  { { "KAMERAWINKEL", "CAMERA ANGLE" } }, { { "WANDWINKEL", "WALL ANGLE" }, { "STEILERE W[NDE IN DEN NEUEN R[UMEN", "STEEPER WALLS IN THE NEW ROOMS" } }, { { "BOSS-KAMERA", "BOSS CAMERA" } }, { { "WEICHE KAMERA", "SOFT CAMERA" } },
  { { "FLIESSENDE OBERWELT", "SEAMLESS OVERWORLD" } },
  { { "ALLE EFFEKTE", "ALL EFFECTS" }, { "WIE DIE TASTE E", "THE SAME AS THE KEY E" } },
  { { "LEUCHTEN UND TIEFE", "GLOW AND DEPTH" }, { "WIE DIE TASTE M", "THE SAME AS THE KEY M" } },
  { { "TAG UND NACHT", "DAY AND NIGHT" }, { "DAS LICHT DRAUSSEN WECHSELT", "THE LIGHT OUTSIDE CHANGES" } },
  { { "UHRZEIT", "TIME OF DAY" }, { "STELLT DIE UHR UM EINE STUNDE", "MOVES THE CLOCK BY ONE HOUR" } },
  { { "- LICHT -", "- LIGHT -" } }, { { "- WETTER -", "- WEATHER -" } }, { { "- WELT -", "- WORLD -" } }, { { "- KAMPF -", "- FIGHT -" } },
  { { "ALLE TEILE EINSCHALTEN", "TURN ALL PARTS ON" }, { "ALLES WIE AM ANFANG", "EVERYTHING AS AT THE START" } },
  { { "LICHTER UND FEUER", "LIGHTS AND FIRE" }, { "FACKELN, LATERNEN, HELLE FENSTER", "TORCHES, LANTERNS, LIT WINDOWS" } },
  { { "LICHTSTIMMUNG", "MOOD OF THE LIGHT" }, { "DIE EIGENEN FARBEN JEDES ORTES", "EACH PLACE HAS ITS OWN COLORS" } },
  { { "LICHTSTRAHLEN", "BEAMS OF LIGHT" }, { "SONNE IM WALD, REGENBOGEN", "SUN IN THE WOODS, RAINBOWS" } },
  { { "NEBEL UND WOLKEN", "FOG AND CLOUDS" }, { "OHNE: DER NEBEL DES ORIGINALS", "WITHOUT: THE FOG OF THE ORIGINAL" } },
  { { "WETTER UND WIND", "WEATHER AND WIND" }, { "SCHNEE, SANDSTURM, BLITZE", "SNOW, SANDSTORM, LIGHTNING" } },
  { { "SPIEGELUNG UND PF]TZEN", "REFLECTIONS AND PUDDLES" }, { "IM WASSER, UND NACH DEM REGEN", "IN THE WATER, AND AFTER THE RAIN" } },
  { { "TIERE", "ANIMALS" }, { "V\\GEL, FR\\SCHE, SCHMETTERLINGE", "BIRDS, FROGS, BUTTERFLIES" } },
  { { "BL[TTER UND FUNKEN", "LEAVES AND SPARKS" }, { "BL[TTER, SAMEN, STAUB, GLITZERN", "LEAVES, SEEDS, DUST, GLITTER" } },
  { { "RAUCH UND KLEINIGKEITEN", "SMOKE AND SMALL THINGS" }, { "SCHORNSTEINE, BLASEN, SEEROSEN", "CHIMNEYS, BUBBLES, WATER LILIES" } },
  { { "SCHWERT", "SWORD" }, { "SPUR, AUFLADEN, WIRBEL, FUNKEN", "TRAIL, CHARGE, SPIN, SPARKS" } },
  { { "ANDERE WAFFEN", "OTHER WEAPONS" }, { "BOMBEN, ST[BE, PFEILE, GEGNER", "BOMBS, RODS, ARROWS, ENEMIES" } },
  { { "GROSSE ZAUBER", "GREAT SPELLS" }, { "BOMBOS, ETHER, BEBEN", "BOMBOS, ETHER, QUAKE" } },
  { { "GL[TTUNG", "SMOOTHING" }, { "RUNDET DIE KANTEN DER PIXEL AB", "ROUNDS THE EDGES OF THE PIXELS" } },
  { { "SCANLINES", "SCANLINES" }, { "DUNKLE LINIEN ZWISCHEN DEN ZEILEN", "DARK LINES BETWEEN THE ROWS" } },
  { { "GRAUSTUFEN", "GRAYSCALE" }, { "DAS BILD OHNE FARBEN", "THE PICTURE WITHOUT COLORS" } },
  { { "R\\HRE (CRT)...", "TUBE (CRT)..." }, { "DAS GLAS EINES ALTEN FERNSEHERS", "THE GLASS OF AN OLD TELEVISION" } },
  { { "TV-SIGNAL...", "TV SIGNAL..." }, { "DAS KABEL ZUM ALTEN FERNSEHER", "THE CABLE TO AN OLD TELEVISION" } },
  { { "FILTER ZUR]CKSETZEN", "RESET FILTERS" }, { "SCHALTET ALLE FILTER AUS", "TURNS ALL FILTERS OFF" } },
  { { "ST[RKE", "STRENGTH" }, { "LEUCHTPUNKTE UND W\\LBUNG EINER R\\HRE", "GLOWING DOTS AND CURVE OF A TUBE" } },
  { { "FORMAT", "FORMAT" }, { "GANZES BILD ODER 4:3 WIE FR]HER", "THE WHOLE PICTURE OR 4:3 AS IT WAS" } },
  { { "PUNKTMUSTER", "DOT PATTERN" }, { "WIE DEUTLICH MAN DIE PUNKTE SIEHT", "HOW CLEARLY THE DOTS SHOW" } },
  { { "ART", "KIND" }, { "FARBS[UME UND UNSCH[RFE ALTER KABEL", "COLOR FRINGES AND BLUR OF OLD CABLES" } },
  { { "S[TTIGUNG", "SATURATION" }, { "WIE KR[FTIG DIE FARBEN SIND", "HOW STRONG THE COLORS ARE" } },
  { { "FARBTON", "HUE" }, { "VERSCHIEBT ALLE FARBEN", "SHIFTS ALL COLORS" } },
  { { "KONTRAST", "CONTRAST" }, { "UNTERSCHIED VON HELL UND DUNKEL", "BETWEEN LIGHT AND DARK" } },
  { { "HELLIGKEIT", "BRIGHTNESS" }, { "WIE HELL DAS BILD IST", "HOW BRIGHT THE PICTURE IS" } },
  { { "SCH[RFE", "SHARPNESS" }, { "WIE SCHARF DIE KANTEN SIND", "HOW SHARP THE EDGES ARE" } },
  { { "LAUTST[RKE", "VOLUME" } }, { { "KLANG NACH ORT", "SOUND OF THE PLACE" } }, { { "EIGENE MUSIK", "OWN MUSIC" } },
  { { "TASTEN BELEGEN...", "KEYS..." } }, { { "ITEMWECHSEL MIT L/R", "SWITCH ITEMS WITH L/R" } }, { { "VIBRATION", "RUMBLE" } },
  { { "SPRACHE DES SPIELS", "LANGUAGE OF THE GAME" } }, { { "SPRACHE DIESES MEN]S", "LANGUAGE OF THIS MENU" } },
};
// The pages. A low one shows three lines at the edge of the picture, so that what changes stays in view.
enum Page { kMain, kGraphics, kCameraPage, kEffectsPage, kFiltersPage, kTubePage, kTvPage, kSoundPage, kControlPage, kLanguagePage, kKeyList, kPages };
struct PageOf { const char *title[2]; int parent; bool low; int count; int item[24]; };
const PageOf kPage[kPages] = {
  { { "EINSTELLUNGEN", "SETTINGS" }, -1, false, 6, { kToGraphics, kToSound, kToControls, kToLanguage, kDefaults, kQuit } },
  { { "GRAFIK", "GRAPHICS" }, kMain, false, 9, { kView, kFull, kVsync, kSharp, kFps, kToCamera, kToEffects, kToFilters, kBack } },
  { { "KAMERA", "CAMERA" }, kGraphics, false, 6, { kAngle, kWallAngle, kCamera, kSoft, kSeamless, kBack } },
  { { "EFFEKTE", "EFFECTS" }, kGraphics, true, 22, { kAll, kGlow, kDay, kHour,
      kHeadLight, kPart + kHd2dFx_Lamps, kPart + kHd2dFx_Mood, kPart + kHd2dFx_Beams,
      kHeadWeather, kPart + kHd2dFx_Fog, kPart + kHd2dFx_Weather, kPart + kHd2dFx_Water,
      kHeadWorld, kPart + kHd2dFx_Animals, kPart + kHd2dFx_Drift, kPart + kHd2dFx_Details,
      kHeadFight, kPart + kHd2dFx_Sword, kPart + kHd2dFx_Weapons, kPart + kHd2dFx_Magic, kAllParts, kBack } },
  { { "BILDFILTER", "PICTURE FILTERS" }, kGraphics, true, 7, { kRefine, kScan, kGrey, kToTube, kToTv, kFilterReset, kBack } },
  { { "R\\HRE (CRT)", "TUBE (CRT)" }, kFiltersPage, true, 4, { kTube, kTubeShape, kTubeFine, kBack } },
  { { "TV-SIGNAL", "TV SIGNAL" }, kFiltersPage, true, 7, { kTv, kTune, kTune + 1, kTune + 2, kTune + 3, kTune + 4, kBack } },
  { { "TON", "SOUND" }, kMain, false, 4, { kVolume, kPlaces, kMusic, kBack } },
  { { "STEUERUNG", "CONTROLS" }, kMain, false, 4, { kToKeys, kItems, kRumble, kBack } },
  { { "SPRACHE", "LANGUAGE" }, kMain, false, 3, { kGame, kLanguage, kBack } },
  { { "TASTEN", "KEYS" }, kControlPage, false, 13, {} },
};
int PageBehind(int item) {  // the page this entry opens, or -1
  switch (item) {
  case kToGraphics: return kGraphics;
  case kToSound: return kSoundPage;
  case kToControls: return kControlPage;
  case kToLanguage: return kLanguagePage;
  case kToCamera: return kCameraPage;
  case kToEffects: return kEffectsPage;
  case kToFilters: return kFiltersPage;
  case kToTube: return kTubePage;
  case kToTv: return kTvPage;
  case kToKeys: return kKeyList;
  default: return -1;
  }
}
bool Heading(int item) { return item >= kHeadLight && item <= kHeadFight; }
// What shows in the picture at once: after a change only a narrow bar covers it for a moment.
bool Live(int item) { return item == kView || item == kSharp || item == kToEffects || item == kAngle || item == kWallAngle; }
const char *const kEffectKeys[kHd2dFx_Count] = { "fx_lamps", "fx_mood", "fx_beams", "fx_fog", "fx_weather", "fx_water", "fx_animals", "fx_drift", "fx_details", "fx_sword", "fx_weapons", "fx_magic" };  // in the file
const char *const kRefineNames[] = { nullptr, "INTERPOLATION", "BILINEAR", "2XSAI", "SUPER EAGLE", "SUPER 2XSAI", "HQ2X", "HQ3X", "HQ4X" };
const char *const kTvNames[][2] = { { nullptr, nullptr }, { "COMPOSITE", "COMPOSITE" }, { "S-VIDEO", "S-VIDEO" }, { "RGB", "RGB" }, { "MONOCHROM", "MONOCHROME" } };
const char *const kControls[13][2] = {
  { "NACH OBEN", "UP" }, { "NACH UNTEN", "DOWN" }, { "NACH LINKS", "LEFT" }, { "NACH RECHTS", "RIGHT" }, { "SELECT (KARTE)", "SELECT (MAP)" }, { "START (ITEMS)", "START (ITEMS)" },
  { "A (HEBEN, LAUFEN)", "A (LIFT, DASH)" }, { "B (SCHWERT)", "B (SWORD)" }, { "X (LANDKARTE)", "X (WORLD MAP)" }, { "Y (ITEM)", "Y (ITEM)" }, { "L (ITEM ZUR]CK)", "L (ITEM BEFORE)" }, { "R (ITEM VOR)", "R (NEXT ITEM)" },
  { "ZUR]CK", "BACK" },
};
const char *T(const char *de, const char *en) { return g_hd2d_prefs.german ? de : en; }

int MusicFiles() {  // which kind of own music there is: 0 none
  static int found = -1;
  if (found >= 0) return found;
  found = 0;
  for (int i = 1; i < 128 && !found; i++)
    for (int kind : { (int)kMsuEnabled_Msu, (int)kMsuEnabled_Opuz }) {
      char name[600];
      snprintf(name, sizeof(name), "%s%d.%s", g_config.msu_path ? g_config.msu_path : "msu/alttp_msu-", i, kind == kMsuEnabled_Opuz ? "opuz" : "pcm");
      if (FILE *f = fopen(name, "rb")) { fclose(f), found = kind; break; }
    }
  return found;
}
void ApplyItems() {
  g_config.features0 = (g_config.features0 & ~kFeatures0_SwitchLR) | (g_hd2d_prefs.item_switch ? kFeatures0_SwitchLR : 0);
  g_wanted_zelda_features = g_config.features0;
}
void SwitchMusic() {
  if (!MusicFiles()) return;
  ZeldaSwitchMsu(g_hd2d_prefs.own_music ? g_config.enable_msu ? g_config.enable_msu : MusicFiles() : 0);
}
void SetPicture(int what, bool on) { if (Hd2d_IsOn(what) != on) Hd2d_Switch(what); }

void Back() {
  const int from = g_page;
  if (kPage[from].parent < 0) { g_open = false; return; }
  g_page = kPage[from].parent, g_row = 0, g_turned = 0;
  for (int i = 0; i < kPage[g_page].count; i++) if (PageBehind(kPage[g_page].item[i]) == from) g_row = i;
}
// Whether it can be changed, and if not what has to be turned on first.
const char *Needs(int item) {
  const Hd2dPrefs &p = g_hd2d_prefs;
  if (item >= kPart && item < kPart + kHd2dFx_Count && !Hd2d_IsOn(2)) return T("ERST ALLE EFFEKTE EINSCHALTEN", "TURN ON ALL EFFECTS FIRST");
  if ((item == kTubeShape || item == kTubeFine) && !p.tube) return T("ERST DIE R\\HRE EINSCHALTEN", "TURN ON THE TUBE FIRST");
  if (item >= kTune && item < kTune + 5 && !p.tv) return T("ERST DAS TV-SIGNAL EINSCHALTEN", "TURN ON THE TV SIGNAL FIRST");
  return nullptr;
}
void Change(int item, int by) {  // by 0: the main button
  Hd2dPrefs &p = g_hd2d_prefs;
  auto flip = [&](int &v) { v = !v; };
  auto step = [&](int &v, int count) { v = (v + (by < 0 ? count - 1 : 1)) % count; };
  if (item == kBack) { if (!by) Back(); return; }
  if (item == kQuit) { if (!by) g_open = false; return; }
  const int page = PageBehind(item);
  if (page >= 0 && !by) { g_page = page, g_row = 0, g_turned = 0; return; }
  if (Needs(item)) return;
  if (Live(item)) g_turned = SDL_GetTicks() + 1;
  if (item >= kPart && item < kPart + kHd2dFx_Count) p.effects_off ^= 1 << (item - kPart);
  else if (item >= kTune && item < kTune + 5) { int &v = p.tune[item - kTune]; v = by ? std::min(std::max(v + by, -10), 10) : 0; }
  else switch (item) {
  case kView: Hd2d_Switch(0); break;
  case kFull: p.fullscreen = (p.fullscreen + (by < 0 ? kScreens - 1 : 1)) % kScreens; break;  // main.c looks at it
  case kVsync: flip(p.vsync); break;
  case kSharp: p.sharp = by < 0 ? p.sharp > 75 ? 75 : 50 : by > 0 ? p.sharp < 75 ? 75 : 100 : p.sharp > 75 ? 75 : p.sharp > 50 ? 50 : 100; break;
  case kFps: Hd2d_Switch(3); break;
  case kToEffects: case kAll: Hd2d_Switch(2); break;
  case kAngle:
    p.angle = by ? std::min(std::max(p.angle + by, (int)kHd2dAngle_Least - kHd2dAngle_Usual), (int)kHd2dAngle_Most - kHd2dAngle_Usual) : 0;
    break;
  case kWallAngle:
    p.wall_less = by ? std::min(std::max(p.wall_less - by, 0), kHd2dWall_Most - kHd2dWall_Least) : 0;
    break;
  case kCamera: flip(p.camera); break;
  case kSoft: flip(p.soft); break;
  case kSeamless: flip(p.seamless); break;
  case kGlow: Hd2d_Switch(1); break;
  case kDay: hd2d::ClockSet(!hd2d::ClockOn()); break;
  case kHour: hd2d::ClockSkip(by < 0 ? -1.0f : 1.0f); break;
  case kAllParts: if (by) return; p.effects_off = 0, SetPicture(2, true); break;
  case kRefine: step(p.refine, 9); break;
  case kScan: step(p.scan, 4); break;
  case kGrey: flip(p.grey); break;
  case kFilterReset: if (by) return; p.refine = p.tv = p.scan = p.grey = p.tube = p.tube_old = p.tube_fine = 0, memset(p.tune, 0, sizeof(p.tune)); break;
  case kTube: step(p.tube, 4); break;
  case kTubeShape: flip(p.tube_old); break;
  case kTubeFine: flip(p.tube_fine); break;
  case kTv: step(p.tv, 5); break;
  case kVolume: p.volume = by ? std::min(std::max(p.volume + by * 8, 0), 128) : p.volume ? 0 : 128; break;
  case kPlaces: flip(p.place_sound); break;
  case kMusic: if (MusicFiles()) flip(p.own_music), SwitchMusic(); break;
  case kRumble: flip(p.rumble); break;
  case kItems: flip(p.item_switch), ApplyItems(); break;
  case kGame: Hd2dLanguage_Step(by); return;
  case kLanguage: flip(p.german); break;
  case kDefaults: {
    if (by) return;
    const int german = p.german, full = p.fullscreen, game = p.game_language;
    const bool music = p.own_music != 0;
    p = Hd2dPrefs{ 1, 1, 1, 1, 1, 1, full, 128, german, 100, 0, 0, 0, 0, {}, 0, 0, 0, 0, game, 0, 1, 1 };
    if (!music) SwitchMusic();
    SetPicture(0, true), SetPicture(1, false), SetPicture(2, true), SetPicture(3, false), hd2d::ClockSet(true), ApplyItems(), ResetControlKeys();
    break;
  }
  default: return;
  }
  Hd2dSettings_Save();
}
void ValueOf(int item, char *to, size_t size) {
  const Hd2dPrefs &p = g_hd2d_prefs;
  const char *const on = T("AN", "ON"), *const off = T("AUS", "OFF");
  const char *text = nullptr;
  to[0] = 0;
  if (item >= kPart && item < kPart + kHd2dFx_Count) text = !Hd2d_IsOn(2) ? "-" : Hd2d_Shows(item - kPart) ? on : off;
  else if (item >= kTune && item < kTune + 5) { snprintf(to, size, p.tv ? p.tune[item - kTune] ? "%+d" : "0" : "-", p.tune[item - kTune]); return; }
  else switch (item) {
  case kView: text = Hd2d_IsOn(0) ? on : off; break;
  case kFull: text = p.fullscreen == 2 ? T("RANDLOS", "BORDERLESS") : p.fullscreen ? on : off; break;
  case kVsync: text = p.vsync ? on : off; break;
  case kSharp: snprintf(to, size, "%d%%%s", p.sharp, p.sharp < 100 ? T(" (SCHNELLER)", " (FASTER)") : ""); return;
  case kFps: text = Hd2d_IsOn(3) ? on : off; break;
  case kToEffects: {
    int parts = 0;
    for (int i = 0; i < kHd2dFx_Count; i++) parts += Hd2d_Shows(i);
    if (Hd2d_IsOn(2) && parts < kHd2dFx_Count) { snprintf(to, size, "%d %s %d", parts, T("VON", "OF"), (int)kHd2dFx_Count); return; }
    text = Hd2d_IsOn(2) ? on : off;
    break;
  }
  case kAll: text = Hd2d_IsOn(2) ? on : off; break;
  case kAngle: snprintf(to, size, "%d %s", kHd2dAngle_Usual + p.angle, T("GRAD", "DEGREES")); return;
  case kWallAngle: snprintf(to, size, "%d %s", kHd2dWall_Most - p.wall_less, T("GRAD", "DEGREES")); return;
  case kCamera: text = p.camera ? on : off; break;
  case kSoft: text = p.soft ? on : off; break;
  case kSeamless: text = p.seamless ? on : off; break;
  case kGlow: text = Hd2d_IsOn(1) ? on : off; break;
  case kDay: text = hd2d::ClockOn() ? on : off; break;
  case kHour: { const float h = hd2d::ClockHour(); snprintf(to, size, "%02d:%02d", (int)h % 24, (int)(h * 60) % 60); return; }
  case kRefine: text = p.refine ? kRefineNames[p.refine] : off; break;
  case kScan: text = p.scan == 1 ? "25%" : p.scan == 2 ? "50%" : p.scan ? T("VOLL", "FULL") : p.tube ? T("WIE R\\HRE", "LIKE THE TUBE") : off; break;
  case kGrey: text = p.grey ? on : off; break;
  case kToTube: case kTube: text = p.tube == 1 ? T("FLACH", "FLAT") : p.tube == 2 ? T("GEW\\LBT", "CURVED") : p.tube ? T("STARK GEW\\LBT", "VERY CURVED") : off; break;
  case kTubeShape: text = !p.tube ? "-" : p.tube_old ? "4:3" : T("GANZES BILD", "WHOLE PICTURE"); break;
  case kTubeFine: text = !p.tube ? "-" : p.tube_fine ? T("FEIN", "FINE") : T("KR[FTIG", "STRONG"); break;
  case kToTv: case kTv: text = p.tv ? kTvNames[p.tv][p.german ? 0 : 1] : off; break;
  case kVolume: snprintf(to, size, "%d%%", (p.volume * 100 + 64) / 128); return;
  case kPlaces: text = p.place_sound ? on : off; break;
  case kMusic: text = !MusicFiles() ? T("KEINE DATEIEN", "NO FILES") : p.own_music ? on : off; break;
  case kRumble: text = p.rumble ? on : off; break;
  case kItems: text = p.item_switch ? on : off; break;
  case kGame: text = Hd2dLanguage_Name(Hd2dLanguage_Now()); break;
  case kLanguage: text = T("DEUTSCH", "ENGLISH"); break;
  default: return;
  }
  snprintf(to, size, "%s", text);
}
void KeyText(int control, char *to, size_t size) {
  size_t n = 0;
  for (const char *c = SDL_GetKeyName(GetControlKey(control)); *c && n + 1 < size; c++) {
    unsigned char u = (unsigned char)*c;
    if (u == 0xc3) {  // the three letters with dots
      u = (unsigned char)*++c;
      if (!u) break;
      u = u == 0xa4 || u == 0x84 ? '[' : u == 0xb6 || u == 0x96 ? '\\' : u == 0xbc || u == 0x9c ? ']' : '?';
    }
    to[n++] = u >= 'a' && u <= 'z' ? u - 32 : u;
  }
  to[n] = 0;
}
}  // namespace

extern "C" void Hd2dSettings_Load(void) {
  Hd2dPrefs &p = g_hd2d_prefs;
  p.item_switch = (g_config.features0 & kFeatures0_SwitchLR) != 0;
  p.fullscreen = g_config.fullscreen != 0;
  SDL_Locale *l = SDL_GetPreferredLocales();
  p.german = l && l->language && !strcmp(l->language, "de");
  SDL_free(l);
  if (getenv("HD2D_DEV")) { p.german = 1, p.vsync = 0; return; }  // checks have nothing to do with what the player chose
  if (FILE *f = fopen(kFile, "r")) {
    char name[32];
    int v;
    while (fscanf(f, "%31s %d", name, &v) == 2) {
      int *const at[] = { &p.camera, &p.soft, &p.rumble, &p.place_sound, &p.own_music, &p.item_switch, &p.fullscreen, &p.german };
      const char *const names[] = { "camera", "soft", "rumble", "places", "music", "items", "fullscreen", "german" };
      for (int i = 0; i < 8; i++) if (!strcmp(name, names[i])) *at[i] = v != 0;
      if (!strcmp(name, "fullscreen")) p.fullscreen = std::min(std::max(v, 0), kScreens - 1);
      if (!strcmp(name, "volume")) p.volume = std::min(std::max(v, 0), 128);
      if (!strcmp(name, "sharp")) p.sharp = v >= 100 ? 100 : v >= 75 ? 75 : 50;
      if (!strcmp(name, "refine")) p.refine = std::min(std::max(v, 0), 8);
      if (!strcmp(name, "tv")) p.tv = std::min(std::max(v, 0), 4);
      if (!strcmp(name, "scan")) p.scan = std::min(std::max(v, 0), 3);
      if (!strcmp(name, "tube")) p.tube = std::min(std::max(v, 0), 3);
      if (!strcmp(name, "tube_old")) p.tube_old = v != 0;
      if (!strcmp(name, "tube_fine")) p.tube_fine = v != 0;
      if (!strcmp(name, "game_language")) p.game_language = v;
      if (!strcmp(name, "grey")) p.grey = v != 0;
      if (!strcmp(name, "vsync")) p.vsync = v != 0;
      if (!strcmp(name, "seamless")) p.seamless = v != 0;
      if (!strcmp(name, "angle")) p.angle = std::min(std::max(v, (int)kHd2dAngle_Least), (int)kHd2dAngle_Most) - kHd2dAngle_Usual;
      if (!strcmp(name, "walls")) p.wall_less = kHd2dWall_Most - std::min(std::max(v, (int)kHd2dWall_Least), (int)kHd2dWall_Most);
      int tune;
      if (sscanf(name, "tune%d", &tune) == 1 && tune >= 0 && tune < 5) p.tune[tune] = std::min(std::max(v, -10), 10);
      if (!strcmp(name, "view")) SetPicture(0, v != 0);
      if (!strcmp(name, "filters")) SetPicture(1, v != 0);
      if (!strcmp(name, "effects")) SetPicture(2, v != 0);
      for (int i = 0; i < kHd2dFx_Count; i++) if (!strcmp(name, kEffectKeys[i])) p.effects_off = (p.effects_off & ~(1 << i)) | (v == 0) << i;
      if (!strcmp(name, "fps")) SetPicture(3, v != 0);
      int k;
      if (sscanf(name, "key%d", &k) == 1 && k >= 0 && k < 12) SetControlKey(k, v);
    }
    fclose(f);
  }
  Hd2d_NoNotice();
  ApplyItems();
  if (!g_config.enable_msu && p.own_music) g_config.enable_msu = MusicFiles();
  else if (!p.own_music) g_config.enable_msu = 0;
  if (MusicFiles()) g_config.audio_freq = MusicFiles() == kMsuEnabled_Opuz ? 48000 : 44100;  // these files only sound right with it
}

extern "C" void Hd2dSettings_Save(void) {
  if (getenv("HD2D_DEV")) return;
  FILE *f = fopen(kFile, "w");
  if (!f) return;
  const Hd2dPrefs &p = g_hd2d_prefs;
  fprintf(f, "view %d\nfilters %d\neffects %d\nfps %d\n", Hd2d_IsOn(0), Hd2d_IsOn(1), Hd2d_IsOn(2), Hd2d_IsOn(3));
  fprintf(f, "camera %d\nsoft %d\nrumble %d\nplaces %d\nmusic %d\nitems %d\nfullscreen %d\ngerman %d\nvolume %d\nsharp %d\n", p.camera, p.soft, p.rumble, p.place_sound, p.own_music, p.item_switch, p.fullscreen, p.german, p.volume, p.sharp);
  fprintf(f, "refine %d\ntv %d\nscan %d\ngrey %d\ntube %d\ntube_old %d\ntube_fine %d\n", p.refine, p.tv, p.scan, p.grey, p.tube, p.tube_old, p.tube_fine);
  fprintf(f, "angle %d\n", kHd2dAngle_Usual + p.angle);
  fprintf(f, "walls %d\n", kHd2dWall_Most - p.wall_less);
  fprintf(f, "vsync %d\nseamless %d\n", p.vsync, p.seamless);
  for (int i = 0; i < kHd2dFx_Count; i++) if (p.effects_off >> i & 1) fprintf(f, "%s 0\n", kEffectKeys[i]);
  if (p.game_language >= 0) fprintf(f, "game_language %d\n", p.game_language);
  for (int i = 0; i < 5; i++) fprintf(f, "tune%d %d\n", i, p.tune[i]);
  for (int i = 0; i < 12; i++) if (ControlKeyChanged(i)) fprintf(f, "key%d %d\n", i, GetControlKey(i));
  fclose(f);
}

extern "C" void Hd2dSettings_Ask(void) {
  if (g_open) g_open = false; else g_ask = true;
}

extern "C" bool Hd2dSettings_Open(void) {
  if (g_ask && !g_zenv.ppu->forcedBlank && g_zenv.ppu->brightness >= 12) g_ask = false, g_open = true, g_page = g_row = 0, g_wait = -1, g_taken = 0;
  return g_open;
}

extern "C" void Hd2dSettings_Key(int key, int cmd) {
  if (g_page == kKeyList && g_wait >= 0) {
    if (!key) return;  // only keys, a controller has its own place in zelda3.ini
    if (key == SDLK_ESCAPE) { g_wait = -1; return; }
    g_taken = !SetControlKey(g_wait, key);
    if (!g_taken) g_wait = -1, Hd2dSettings_Save();
    return;
  }
  const PageOf &page = kPage[g_page];
  const int rows = page.count, c = cmd - kKeys_Controls;
  auto is = [&](int sym, int control) { return key == sym || (cmd && c == control); };
  auto move = [&](int by) {
    do g_row = (g_row + rows + by) % rows; while (g_page != kKeyList && Heading(page.item[g_row]));
  };
  g_taken = 0;
  if (is(SDLK_UP, 0)) move(-1);
  else if (is(SDLK_DOWN, 1)) move(1);
  else if (key == SDLK_ESCAPE || cmd == kKeys_Settings || (cmd && c == 7)) Back();
  else if (is(SDLK_LEFT, 2) || is(SDLK_RIGHT, 3)) {
    if (g_page != kKeyList) Change(page.item[g_row], is(SDLK_LEFT, 2) ? -1 : 1);
  } else if (is(SDLK_RETURN, 5) || (cmd && c == 6) || key == SDLK_KP_ENTER || key == SDLK_SPACE) {
    if (g_page != kKeyList) Change(page.item[g_row], 0);
    else if (g_row == 12) Back();
    else if (key) g_wait = g_row;
  }
}

extern "C" void Hd2dSettings_Draw(unsigned *pixels, int width, int height, int red_shift) {
  if (!g_open || width < 256 || height < 224) return;
  auto colour = [&](unsigned r, unsigned g, unsigned b, unsigned a = 255) { return a << 24 | r << red_shift | g << 8 | b << (16 - red_shift); };
  const unsigned gold = colour(0xd8, 0xa8, 0x30), white = colour(0xf8, 0xf8, 0xf8), grey = colour(0xa8, 0xa8, 0xb8), dark = colour(0x10, 0x10, 0x18), bright = colour(0xf8, 0xe0, 0x80), bar = colour(0x40, 0x34, 0x18);
  auto frame = [&](int x0, int y0, int w, int h, int line) {
    for (int y = 0; y < h; y++)
      for (int x = 0; x < w; x++) {
        const bool corner = (x == 0 || x == w - 1) && (y == 0 || y == h - 1), rim = x == 0 || y == 0 || x == w - 1 || y == h - 1 || y == line;
        if (!corner) pixels[(y0 + y) * width + x0 + x] = rim ? gold : dark;
      }
  };
  const int tongue = g_hd2d_prefs.german ? 0 : 1;
  const PageOf &page = kPage[g_page];
  const int here_item = g_page == kKeyList ? -1 : page.item[g_row];
  // The bars lie at the lower edge, or at the upper one where Link would be below them.
  const bool above = (main_module_index == 7 || main_module_index == 9) && (int16)(link_y_coord - BG2VOFS_copy2) > 136;
  if (!page.low && here_item >= 0 && Live(here_item) && g_turned && SDL_GetTicks() + 1 - g_turned < 1800) {  // only a narrow bar, or nobody sees what changes
    const bool wall = here_item == kWallAngle, slides = here_item == kAngle || wall;
    const int w = 184, h = slides ? 27 : 17, x0 = (width - w) / 2, y0 = above ? 4 : height - h - 4, most = wall ? kHd2dWall_Most - kHd2dWall_Least : kHd2dAngle_Most - kHd2dAngle_Least, at = wall ? most - g_hd2d_prefs.wall_less : kHd2dAngle_Usual + g_hd2d_prefs.angle - kHd2dAngle_Least;
    frame(x0, y0, w, h, 0);
    char value[40], name[40];
    ValueOf(here_item, value, sizeof(value));
    snprintf(name, sizeof(name), "%s", kEntries[here_item].name[tongue]);
    if (char *dots = strstr(name, "...")) *dots = 0;
    hd2d::Text(pixels, width, x0 + 9, y0 + 5, name, white);
    hd2d::Text(pixels, width, x0 + w - 9 - (int)strlen(value) * 6, y0 + 5, value, bright);
    if (!slides) return;
    const int long_ = w - 20, knob = at * (long_ - 4) / most, usual = wall ? long_ - 4 : (kHd2dAngle_Usual - kHd2dAngle_Least) * (long_ - 4) / most;
    for (int x = 0; x < long_; x++) for (int y = 18; y < 20; y++) pixels[(y0 + y) * width + x0 + 10 + x] = x < knob ? gold : bar;
    for (int y = 21; y < 23; y++) for (int x = 1; x < 3; x++) pixels[(y0 + y) * width + x0 + 10 + usual + x] = grey;  // a mark below the usual one
    for (int y = 16; y < 22; y++) for (int x = 0; x < 4; x++) pixels[(y0 + y) * width + x0 + 10 + knob + x] = bright;
    return;
  }
  if (page.low) {  // what a filter or an effect does has to be seen
    const int count = page.count;
    const int w = 248, h = 60, x0 = (width - w) / 2, y0 = above ? 4 : height - h - 4;
    frame(x0, y0, w, h, 14);
    hd2d::Text(pixels, width, x0 + (w - (int)strlen(page.title[tongue]) * 6) / 2, y0 + 4, page.title[tongue], bright);
    for (int x = 1; x < w - 1; x++) pixels[(y0 + 46) * width + x0 + x] = gold;
    for (int k = -1; k <= 1; k++) {
      const int i = page.item[(g_row + k + count) % count], y = y0 + 26 + k * 10;
      char value[40], shown[48];
      ValueOf(i, value, sizeof(value));
      if (!k) for (int v = -2; v < 9; v++) for (int x = 4; x < w - 4; x++) pixels[(y + v) * width + x0 + x] = bar;
      const bool opens = PageBehind(i) >= 0;
      snprintf(shown, sizeof(shown), !k && !opens && value[0] && strcmp(value, "-") ? "< %s >" : "%s", value);
      hd2d::Text(pixels, width, x0 + 10, y, kEntries[i].name[tongue], Heading(i) ? gold : k ? grey : white);
      hd2d::Text(pixels, width, x0 + w - 10 - (int)strlen(shown) * 6, y, shown, k ? grey : bright);
    }
    const char *does = Needs(here_item);
    if (!does) does = PageBehind(here_item) >= 0 && here_item != kToTube && here_item != kToTv ? "" : kEntries[here_item].help[tongue];
    hd2d::Text(pixels, width, x0 + (w - (int)strlen(does) * 6) / 2, y0 + 50, does, grey);
    return;
  }
  const bool keys = g_page == kKeyList;
  const int rows = page.count, step = 10, w = 224, h = rows * step + 32, x0 = (width - w) / 2, y0 = (height - h) / 2;
  frame(x0, y0, w, h, 14);
  hd2d::Text(pixels, width, x0 + (w - (int)strlen(page.title[tongue]) * 6) / 2, y0 + 4, page.title[tongue], bright);
  for (int i = 0; i < rows; i++) {
    const int y = y0 + 19 + i * step;
    const bool here = i == g_row;
    char value[40] = "";
    if (!keys) ValueOf(page.item[i], value, sizeof(value));
    else if (i < 12) KeyText(i, value, sizeof(value));
    if (here) for (int k = -2; k < 9; k++) for (int x = 4; x < w - 4; x++) pixels[(y + k) * width + x0 + x] = bar;
    if (here && g_wait >= 0) snprintf(value, sizeof(value), "%s", g_taken ? T("SCHON BELEGT", "ALREADY USED") : T("TASTE DR]CKEN", "PRESS A KEY"));
    hd2d::Text(pixels, width, x0 + 10, y, keys ? kControls[i][tongue] : kEntries[page.item[i]].name[tongue], here ? white : grey);
    hd2d::Text(pixels, width, x0 + w - 10 - (int)strlen(value) * 6, y, value, here ? bright : grey);
  }
  const char *told = Hd2d_TextShown(), *help = told;
  if (!help) {
    if (keys) help = g_wait >= 0 ? T("ESC: DOCH NICHT", "ESC: KEEP IT") : T("ENTER: NEUE TASTE   ESC: ZUR]CK", "ENTER: NEW KEY   ESC: BACK");
    else if (here_item == kGame) help = Hd2dLanguage_Others() ? T("WEITERE: ROM INS FENSTER ZIEHEN", "MORE: DROP A ROM ONTO THE WINDOW") : T("ANDERE: ROM INS FENSTER ZIEHEN", "OTHERS: DROP A ROM ONTO THE WINDOW");
    else if (g_page == kMain) help = T("ENTER: \\FFNEN   ESC: SCHLIESSEN", "ENTER: OPEN   ESC: CLOSE");
    else if (PageBehind(here_item) >= 0) help = T("ENTER: \\FFNEN   ESC: ZUR]CK", "ENTER: OPEN   ESC: BACK");
    else help = T("PFEILE: [NDERN   ESC: ZUR]CK", "ARROWS: CHANGE   ESC: BACK");
  }
  hd2d::Text(pixels, width, x0 + (w - (int)strlen(help) * 6) / 2, y0 + h - 10, help, colour(0x80, 0x80, 0x90));
}
