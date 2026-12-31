#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <SDL.h>
#include "hd2d/clock.h"
#include "hd2d/weather.h"
#include "hd2d/figures.h"
#include "hd2d/hd2d.h"
#include "hd2d/language.h"
#include "hd2d/notice.h"
#include "hd2d/settings.h"
#include "hd2d/states.h"
#include "hd2d/texts.h"
extern "C" {
#include "src/config.h"
#include "src/features.h"
#include "src/zelda_rtl.h"
#include "src/audio.h"
#include "src/variables.h"
#include "snes/ppu.h"
}

static Hd2dPrefs WithStart(Hd2dPrefs p) {
  p.angle = kHd2dAngle_Start - kHd2dAngle_Usual, p.wall_less = kHd2dWall_Most - kHd2dWall_Start, p.room_lens = kHd2dLens_Start;
  return p;
}
Hd2dPrefs g_hd2d_prefs = WithStart({ 1, 1, 1, 1, 1, 1, 0, 128, 1, 100, 0, 0, 0, 0, {}, 0, 0, 0, 0, 1, 0, {}, 1, 2, 1, 1, 5, 4, -1, 0, 1, 2, 0, 2, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 });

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
bool g_sure;                 // a used slot was chosen to be saved: once more and it is overwritten

// Everything the menu can show. kPart and kTune are the first of a run.
enum Item {
  kToSave, kToLoad, kToGraphics, kToSound, kToControls, kToLanguage, kDefaults, kQuit, kBack,
  kView, kFull, kWindow, kVsync, kAspect, kHighRefresh, kSharp, kFps, kToCamera, kToEffects, kToFilters,
  kAngle, kWallAngle, kWallSteep, kLens, kCamera, kSoft, kSeamless,
  kAll, kGlow, kDay, kHour, kHeadLight, kHeadWeather, kHeadWorld, kHeadFight, kAllParts,
  kPart, kRefine = kPart + kHd2dFx_Count, kScan, kGrey, kToTube, kToTv, kFilterReset,
  kTube, kTubeShape, kTubeFine,
  kTv, kTune, kVolume = kTune + 5, kPlaces, kMusic,
  kToKeys, kToPad, kItems, kItemOnX, kItemOnLR, kExtendedInv, kRumble,
  kGame, kLanguage, kAchievements,
  // The clock, the year and the rain
  kToTime, kToSky, kToWorld,
  kSeason, kYear, kClock,
  kSkyOn, kSkyOften, kSkyRain, kSkyDark, kSkyWind, kSkyLightning, kSkyThunder, kSkySound, kSkyPuddles, kSkyNow,
  kLawn, kSand, kTracks, kFigure, kSeeLink,
  kToRules, kRule,  // the switches of [Features] in zelda3.ini, from kRule on: those up to kRule + 12
  // The cheats, all off to start
  kToCheats = kRule + 13, kCheatsLife, kCheatsOneHit, kCheatsMagic, kCheatsBombs, kCheatsArrows, kCheatsRupees, kCheatsClip, kCheatsKill, kCheatsRefill, kCheatsKey,
  kItemCount
};
// [ \ ] stand for the three letters with dots. The second pair says in one line of at most 37 letters what it does.
struct Entry { const char *name[2], *help[2]; };
const Entry kEntries[kItemCount] = {
  { { "SPIELSTAND SPEICHERN...", "SAVE STATE..." } }, { { "SPIELSTAND LADEN...", "LOAD STATE..." } },
  { { "GRAFIK...", "GRAPHICS..." } }, { { "TON...", "SOUND..." } }, { { "STEUERUNG...", "CONTROLS..." } }, { { "SPRACHE...", "LANGUAGE..." } },
  { { "ALLES ZUR]CKSETZEN", "RESET EVERYTHING" } }, { { "ZUR]CK ZUM SPIEL", "BACK TO THE GAME" } }, { { "ZUR]CK", "BACK" }, { "EINE SEITE ZUR]CK", "ONE PAGE BACK" } },
  { { "3D-ANSICHT", "3D VIEW" } }, { { "VOLLBILD", "FULL SCREEN" } }, { { "FENSTERGR\\SSE", "WINDOW SIZE" }, { "GR\\SSE DES FENSTERS IN PIXELN", "SIZE OF THE WINDOW IN PIXELS" } }, { { "VSYNC", "VSYNC" } },
  { { "SEITENVERH[LTNIS", "ASPECT RATIO" }, { "4:3, 16:9, 16:10 ODER 18:9", "4:3, 16:9, 16:10 OR 18:9" } },
  { { "FL]SSIGKEIT [BER 60 HZ", "SMOOTHNESS ABOVE 60 HZ" }, { "ZEICHNET SO OFT WIE DER BILDSCHIRM", "DRAWS AT THE REFRESH RATE OF THE SCREEN" } },
  { { "3D-AUFL\\SUNG", "3D RESOLUTION" } }, { { "BILDRATE ZEIGEN", "SHOW FRAME RATE" } },
  { { "KAMERA...", "CAMERA..." } }, { { "EFFEKTE...", "EFFECTS..." } }, { { "BILDFILTER...", "PICTURE FILTERS..." } },
  { { "KAMERAWINKEL", "CAMERA ANGLE" } }, { { "WANDH\\HE", "WALL HEIGHT" }, { "WIE HOCH DIE W[NDE IN R[UMEN SIND", "HOW HIGH THE WALLS IN ROOMS ARE" } },
  { { "WANDWINKEL", "WALL ANGLE" }, { "WIE STEIL DIE W[NDE STEHEN", "HOW STEEP THE WALLS STAND" } }, { { "GERADE KAMERA", "STRAIGHT CAMERA" }, { "WENIGER SCHR[GE LINIEN IN R[UMEN", "FEWER SLANTING LINES IN ROOMS" } }, { { "BOSS-KAMERA", "BOSS CAMERA" } }, { { "WEICHE KAMERA", "SOFT CAMERA" } },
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
  { { "TASTEN BELEGEN...", "KEYS..." } }, { { "CONTROLLER BELEGEN...", "CONTROLLER..." } }, { { "ITEMWECHSEL MIT L/R", "SWITCH ITEMS WITH L/R" } },
  { { "X-TASTE F]R OBJEKTE", "X KEY FOR ITEMS" } }, { { "L- UND R-TASTE F]R OBJEKTE", "L AND R KEYS FOR ITEMS" } },
  { { "ERWEITERTES INVENTAR", "EXTENDED INVENTORY" }, { "24 OBJEKTE IN SECHS SPALTEN", "24 ITEMS IN SIX COLUMNS" } }, { { "VIBRATION", "RUMBLE" } },
  { { "SPRACHE DES SPIELS", "LANGUAGE OF THE GAME" } }, { { "SPRACHE DIESES MEN]S", "LANGUAGE OF THIS MENU" } },
  { { "ERFOLGE", "ACHIEVEMENTS" }, { "LOKALE RETROACHIEVEMENTS", "LOCAL RETROACHIEVEMENTS" } },
  { { "UHR UND JAHRESZEITEN...", "CLOCK AND SEASONS..." } }, { { "WETTER...", "WEATHER..." } }, { { "BODEN, LINK...", "GROUND, LINK..." } },
  { { "JAHRESZEIT", "SEASON" } }, { { "EIN JAHR DAUERT", "A YEAR TAKES" } }, { { "UHR ANZEIGEN", "SHOW THE TIME" } },
  { { "REGENSCHAUER UND WIND", "SHOWERS AND WIND" } }, { { "WIE OFT", "HOW OFTEN" } }, { { "ST[RKE", "STRENGTH" } }, { { "DUNKLER HIMMEL", "DARK SKY" } }, { { "WIND UND LAUB", "WIND AND LEAVES" } },
  { { "BLITZE", "LIGHTNING" } }, { { "DONNER", "THUNDER" } }, { { "REGENGER[USCH", "SOUND OF THE RAIN" } }, { { "PF]TZEN", "PUDDLES" } }, { { "JETZT REGNEN", "LET IT RAIN NOW" } },
  { { "KURZES GRAS (3D)", "SHORT GRASS (3D)" }, { "HALME AUF DEN GR]NEN FL[CHEN", "BLADES ON THE GREEN GROUND" } },
  { { "SANDWEGE (3D)", "SANDY PATHS (3D)" }, { "K\\RNER UND STEINCHEN", "GRAINS AND SMALL STONES" } },
  { { "FUSSSPUREN", "FOOTPRINTS" }, { "SPUREN IM SAND ODER AUCH IM GRAS", "TRACKS IN THE SAND OR IN GRASS TOO" } },
  { { "LINK-FIGUR", "LOOK OF LINK" }, { "GILT F]R DIESEN SPIELSTAND", "FOR THIS SAVED GAME" } },
  { { "DURCHBLICK AUF LINK", "SEE LINK THROUGH THINGS" } },
  { { "SPIELREGELN...", "GAMEPLAY..." } },
  { { "BEIM RENNEN LENKEN", "TURN WHILE DASHING" }, { "RICHTUNG IM LAUF [NDERN", "CHANGE DIRECTION WHILE RUNNING" } },
  { { "SCHWERT SAMMELT EIN", "SWORD COLLECTS ITEMS" }, { "HERZEN UND RUBINE MIT DEM SCHWERT", "HEARTS AND RUPEES WITH THE SWORD" } },
  { { "SCHWERT BRICHT T\\PFE", "SWORD BREAKS POTS" }, { "AB DEM ZWEITEN SCHWERT", "FROM THE SECOND SWORD ON" } },
  { { "SPIEGEL IN BEIDE WELTEN", "MIRROR WORKS BOTH WAYS" }, { "AUCH VON DER LICHT- IN DIE DUNKELWELT", "ALSO FROM LIGHT TO DARK WORLD" } },
  { { "L/R: NUR 4 ITEMS", "L/R: FIRST 4 ITEMS ONLY" }, { "DIE ERSTEN VIER IM MEN]", "THE FIRST FOUR IN THE ITEM SCREEN" } },
  { { "VIER BOMBEN ZUGLEICH", "FOUR BOMBS AT ONCE" }, { "STATT ZWEI", "INSTEAD OF TWO" } },
  { { "BIS 9999 RUBINE", "CARRY 9999 RUPEES" }, { "STATT 999", "INSTEAD OF 999" } },
  { { "VOLLE VORR[TE IN GELB", "FULL COUNTS IN YELLOW" }, { "RUBINE, BOMBEN UND PFEILE", "RUPEES, BOMBS AND ARROWS" } },
  { { "WARNTON BEI WENIG LEBEN", "LOW HEALTH BEEP" }, { "DAS PIEPEN BEI WENIG HERZEN", "THE BEEP WHEN HEARTS RUN LOW" } },
  { { "VORSPANN ABK]RZEN", "SKIP INTRO WITH A BUTTON" }, { "EINE TASTE BEIM SPIELSTART", "PRESS ONE WHILE THE GAME STARTS" } },
  { { "VOGELFLUG ABBRECHEN", "CANCEL BIRD TRAVEL" }, { "MIT DER TASTE X", "WITH THE BUTTON X" } },
  { { "FEHLER BEHEBEN", "BUG FIXES" }, { "KLEINE FEHLER DES ORIGINALS", "SMALL GLITCHES OF THE ORIGINAL" } },
  { { "FEHLER MIT SPIELFOLGEN", "GAMEPLAY BUG FIXES" }, { "DAS SPIEL VERH[LT SICH DANN ANDERS", "THESE CHANGE HOW THE GAME PLAYS" } },
  { { "CHEATS...", "CHEATS..." } },
  { { "UNBEGRENZTE LEBEN", "UNLIMITED LIFE" } }, { { "JEDER TREFFER TOTET", "ONE-HIT KILL" } },
  { { "UNBEGRENZTE MAGIE", "UNLIMITED MAGIC" } }, { { "UNBEGRENZTE BOMBEN", "UNLIMITED BOMBS" } },
  { { "UNBEGRENZTE PFEILE", "UNLIMITED ARROWS" } }, { { "UNBEGRENZTE RUPEE", "UNLIMITED RUPEE" } },
  { { "DURCH W[NDE GEHEN", "WALK THROUGH WALLS" }, { "MIT DER TASTE STRG+E", "WITH THE CTRL+E KEY" } },
  { { "LINK T\\TEN", "KILL LINK" }, { "MIT DER TASTE STRG+K", "WITH THE CTRL+K KEY" } },
  { { "AUFF]LLEN", "REFILL" }, { "HERZ, MAGIE, BOMBEN, PFEILE, RUPEE", "HEARTS, MAGIC, BOMBS, ARROWS, RUPEES" } },
  { { "SCHL]SSEL", "GIVE KEYS" }, { "TASTE O GIBT EINEN", "THE O KEY GIVES A KEY" } },
};
// The bits of those switches, in the order of the menu. The bit of the beep turns it off.
const uint32 kRuleBit[13] = { kFeatures0_TurnWhileDashing, kFeatures0_CollectItemsWithSword, kFeatures0_BreakPotsWithSword, kFeatures0_MirrorToDarkworld, kFeatures0_SwitchLRLimit,
  kFeatures0_MoreActiveBombs, kFeatures0_CarryMoreRupees, kFeatures0_ShowMaxItemsInYellow, kFeatures0_DisableLowHealthBeep, kFeatures0_SkipIntroOnKeypress,
  kFeatures0_CancelBirdTravel, kFeatures0_MiscBugFixes, kFeatures0_GameChangingBugFixes };
uint32 g_ini_features;  // as zelda3.ini has them
// The pages. A low one shows three lines at the edge of the picture, so that what changes stays in view.
enum Page { kMain, kGraphics, kCameraPage, kEffectsPage, kFiltersPage, kTubePage, kTvPage, kSoundPage, kControlPage, kLanguagePage, kKeyList, kPadList, kTimePage, kSkyPage, kWorldPage, kSavePage, kLoadPage, kRulesPage, kCheatsPage, kPages };
const char *const kSeasonNames[4][2] = { { "FR]HLING", "SPRING" }, { "SOMMER", "SUMMER" }, { "HERBST", "AUTUMN" }, { "WINTER", "WINTER" } };
struct PageOf { const char *title[2]; int parent; bool low; int count; int item[24]; };
const PageOf kPage[kPages] = {
  { { "EINSTELLUNGEN", "SETTINGS" }, -1, false, 15, { kToSave, kToLoad, kToFilters, kToTime, kToSky, kToWorld, kToGraphics, kToSound, kToControls, kToRules, kToLanguage, kAchievements, kToCheats, kDefaults, kQuit } },
  { { "GRAFIK", "GRAPHICS" }, kMain, false, 11, { kView, kFull, kWindow, kVsync, kAspect, kHighRefresh, kSharp, kFps, kToCamera, kToEffects, kBack } },
  { { "KAMERA", "CAMERA" }, kGraphics, false, 9, { kAngle, kWallAngle, kWallSteep, kLens, kCamera, kSoft, kSeamless, kSeeLink, kBack } },
  { { "EFFEKTE", "EFFECTS" }, kGraphics, true, 20, { kAll, kGlow,
      kHeadLight, kPart + kHd2dFx_Lamps, kPart + kHd2dFx_Mood, kPart + kHd2dFx_Beams,
      kHeadWeather, kPart + kHd2dFx_Fog, kPart + kHd2dFx_Weather, kPart + kHd2dFx_Water,
      kHeadWorld, kPart + kHd2dFx_Animals, kPart + kHd2dFx_Drift, kPart + kHd2dFx_Details,
      kHeadFight, kPart + kHd2dFx_Sword, kPart + kHd2dFx_Weapons, kPart + kHd2dFx_Magic, kAllParts, kBack } },
  { { "BILDFILTER", "PICTURE FILTERS" }, kMain, true, 7, { kRefine, kScan, kGrey, kToTube, kToTv, kFilterReset, kBack } },
  { { "R\\HRE (CRT)", "TUBE (CRT)" }, kFiltersPage, true, 4, { kTube, kTubeShape, kTubeFine, kBack } },
  { { "TV-SIGNAL", "TV SIGNAL" }, kFiltersPage, true, 7, { kTv, kTune, kTune + 1, kTune + 2, kTune + 3, kTune + 4, kBack } },
  { { "TON", "SOUND" }, kMain, false, 4, { kVolume, kPlaces, kMusic, kBack } },
  { { "STEUERUNG", "CONTROLS" }, kMain, false, 8, { kToKeys, kToPad, kItems, kItemOnX, kItemOnLR, kExtendedInv, kRumble, kBack } },
  { { "SPRACHE", "LANGUAGE" }, kMain, false, 3, { kGame, kLanguage, kBack } },
  { { "TASTEN", "KEYS" }, kControlPage, false, 13, {} },
  { { "CONTROLLER", "CONTROLLER" }, kControlPage, false, kPadControls + 1, {} },
  { { "UHR UND JAHRESZEITEN", "CLOCK AND SEASONS" }, kMain, false, 6, { kSeason, kYear, kDay, kHour, kClock, kBack } },
  { { "WETTER", "WEATHER" }, kMain, false, 11, { kSkyOn, kSkyOften, kSkyRain, kSkyDark, kSkyWind, kSkyLightning, kSkyThunder, kSkySound, kSkyPuddles, kSkyNow, kBack } },
  { { "BODEN, LINK", "GROUND, LINK" }, kMain, true, 5, { kFigure, kLawn, kSand, kTracks, kBack } },
  { { "SPIELSTAND SPEICHERN", "SAVE STATE" }, kMain, false, kHd2dStates, {} },
  { { "SPIELSTAND LADEN", "LOAD STATE" }, kMain, false, kHd2dStates, {} },
  { { "SPIELREGELN", "GAMEPLAY" }, kMain, false, 14, { kRule, kRule + 1, kRule + 2, kRule + 3, kRule + 4, kRule + 5, kRule + 6, kRule + 7, kRule + 8, kRule + 9, kRule + 10, kRule + 11, kRule + 12, kBack } },
  { { "CHEATS", "CHEATS" }, kMain, false, 11, { kCheatsLife, kCheatsOneHit, kCheatsMagic, kCheatsBombs, kCheatsArrows, kCheatsRupees, kCheatsClip, kCheatsKill, kCheatsRefill, kCheatsKey, kBack } },
};
int PageBehind(int item) {  // the page this entry opens, or -1
  switch (item) {
  case kToSave: return kSavePage;
  case kToLoad: return kLoadPage;
  case kToGraphics: return kGraphics;
  case kToSound: return kSoundPage;
  case kToControls: return kControlPage;
  case kToLanguage: return kLanguagePage;
  case kToCamera: return kCameraPage;
  case kToEffects: return kEffectsPage;
  case kToFilters: return kFiltersPage;
  case kToTime: return kTimePage;
  case kToSky: return kSkyPage;
  case kToWorld: return kWorldPage;
  case kToTube: return kTubePage;
  case kToTv: return kTvPage;
  case kToRules: return kRulesPage;
  case kToCheats: return kCheatsPage;
  case kToKeys: return kKeyList;
  case kToPad: return kPadList;
  default: return -1;
  }
}
bool Binding() { return g_page == kKeyList || g_page == kPadList; }  // a list of the twelve buttons
bool Slots() { return g_page == kSavePage || g_page == kLoadPage; }  // the pictures of the save states
bool Heading(int item) { return item >= kHeadLight && item <= kHeadFight; }
// What shows in the picture at once: after a change only a narrow bar covers it for a moment.
bool Live(int item) { return item == kView || item == kSharp || item == kToEffects || item == kAngle || item == kWallAngle || item == kWallSteep || item == kLens; }
const char *const kEffectKeys[kHd2dFx_Count] = { "fx_lamps", "fx_mood", "fx_beams", "fx_fog", "fx_weather", "fx_water", "fx_animals", "fx_drift", "fx_details", "fx_sword", "fx_weapons", "fx_magic" };  // in the file
const char *const kSkyKeys[9] = { "showers", "showers_often", "rain", "rain_dark", "rain_wind", "lightning", "thunder", "rain_sound", "puddles" };
const char *const kRefineNames[] = { nullptr, "INTERPOLATION", "BILINEAR", "2XSAI", "SUPER EAGLE", "SUPER 2XSAI", "HQ2X", "HQ3X", "HQ4X" };
const char *const kTvNames[][2] = { { nullptr, nullptr }, { "COMPOSITE", "COMPOSITE" }, { "S-VIDEO", "S-VIDEO" }, { "RGB", "RGB" }, { "MONOCHROM", "MONOCHROME" } };
const char *const kControls[13][2] = {
  { "NACH OBEN", "UP" }, { "NACH UNTEN", "DOWN" }, { "NACH LINKS", "LEFT" }, { "NACH RECHTS", "RIGHT" }, { "SELECT (KARTE)", "SELECT (MAP)" }, { "START (ITEMS)", "START (ITEMS)" },
  { "A (HEBEN, LAUFEN)", "A (LIFT, DASH)" }, { "B (SCHWERT)", "B (SWORD)" }, { "X (LANDKARTE)", "X (WORLD MAP)" }, { "Y (ITEM)", "Y (ITEM)" }, { "L (ITEM ZUR]CK)", "L (ITEM BEFORE)" }, { "R (ITEM VOR)", "R (NEXT ITEM)" },
  { "ZUR]CK", "BACK" },
};
const char *const kBesides[kPadControls - 12][2] = { { "SCHNELL SPEICHERN", "QUICK SAVE" }, { "SCHNELL LADEN", "QUICK LOAD" }, { "SPIEL NEU STARTEN", "RESET GAME" } };
int BindRows() { return g_page == kPadList ? (int)kPadControls : 12; }  // below them: back
const char *T(const char *de, const char *en) { return Hd2d_T(de, en); }
const char *Say(const char *const two[2]) { return two[0] ? T(two[0], two[1]) : ""; }  // of a pair in a table

void Capitals(const char *c, char *to, size_t size) {  // as the letters of the menu have them
  size_t n = 0;
  for (; *c && n + 1 < size; c++) {
    unsigned char u = (unsigned char)*c;
    if (u == 0xc3) {  // the three letters with dots
      u = (unsigned char)*++c;
      if (!u) break;
      const char dots = u == 0xa4 || u == 0x84 ? '[' : u == 0xb6 || u == 0x96 ? '\\' : u == 0xbc || u == 0x9c ? ']' : 0;
      if (dots) u = dots;
      else if (n + 2 < size) to[n++] = (char)0xc3;
    }
    to[n++] = u >= 'a' && u <= 'z' ? u - 32 : u;
  }
  to[n] = 0;
}

int g_music = -1;
int MusicFiles() {  // which kind of own music there is: 0 none
  int &found = g_music;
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
void ApplyRules() {
  const Hd2dPrefs &p = g_hd2d_prefs;
  g_config.features0 = (g_ini_features & ~(uint32)(p.rules_set | kFeatures0_SwitchLR | kFeatures0_ExtendedInventory)) | (p.rules_on & p.rules_set)
    | (p.item_switch ? kFeatures0_SwitchLR : 0) | (p.extended_inventory ? kFeatures0_ExtendedInventory : 0);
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
  if (item == kRule + 4 && !p.item_switch) return T("ERST ITEMWECHSEL MIT L/R EINSCHALTEN", "TURN ON SWITCH ITEMS WITH L/R FIRST");
  if ((item == kTubeShape || item == kTubeFine) && !p.tube) return T("ERST DIE R\\HRE EINSCHALTEN", "TURN ON THE TUBE FIRST");
  if (item > kSkyOn && item <= kSkyNow && !p.weather) return "";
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
  if (page >= 0 && !by) { g_page = page, g_row = 0, g_turned = 0, g_sure = false; return; }
  if (Needs(item)) return;
  if (Live(item)) g_turned = SDL_GetTicks() + 1;
  if (item >= kPart && item < kPart + kHd2dFx_Count) p.effects_off ^= 1 << (item - kPart);
  else if (item >= kTune && item < kTune + 5) { int &v = p.tune[item - kTune]; v = by ? std::min(std::max(v + by, -10), 10) : 0; }
  else if (item >= kRule && item < kRule + 13) {
    const uint32 bit = kRuleBit[item - kRule];
    p.rules_on = (p.rules_on & ~bit) | (~g_config.features0 & bit), p.rules_set |= bit, ApplyRules();
  }
  else switch (item) {
  case kView: Hd2d_Switch(0); break;
  case kFull: p.fullscreen = (p.fullscreen + (by < 0 ? kScreens - 1 : 1)) % kScreens; break;  // main.c looks at it
  case kWindow: Hd2dWindow_Step(by); break;
  case kVsync: flip(p.vsync); break;
  case kAspect: step(p.aspect, 4), Hd2dAspect_Apply(); break;
  case kHighRefresh: flip(p.high_refresh), Hd2dHighRefresh_Reset(); break;
  case kSharp: p.sharp = by < 0 ? p.sharp > 75 ? 75 : 50 : by > 0 ? p.sharp < 75 ? 75 : 100 : p.sharp > 75 ? 75 : p.sharp > 50 ? 50 : 100; break;
  case kFps: Hd2d_Switch(3); break;
  case kToEffects: case kAll: Hd2d_Switch(2); break;
  case kAngle:
    p.angle = by ? std::min(std::max(p.angle + by, (int)kHd2dAngle_Least - kHd2dAngle_Usual), (int)kHd2dAngle_Most - kHd2dAngle_Usual) : kHd2dAngle_Start - kHd2dAngle_Usual;
    break;
  case kWallAngle:
    p.wall_less = by ? std::min(std::max(p.wall_less - by, 0), kHd2dWall_Most - kHd2dWall_Least) : kHd2dWall_Most - kHd2dWall_Start;
    break;
  case kWallSteep: p.wall_steep = by ? std::min(std::max(p.wall_steep + by, (int)kHd2dSteep_Least), (int)kHd2dSteep_Most) : 0; break;
  case kLens: p.room_lens = by ? std::min(std::max(p.room_lens + by, 0), (int)kHd2dLens_Most) : kHd2dLens_Start; break;
  case kCamera: flip(p.camera); break;
  case kSoft: flip(p.soft); break;
  case kSeamless: flip(p.seamless); break;
  case kGlow: Hd2d_Switch(1); break;
  case kDay: hd2d::ClockSet((hd2d::ClockMode() + (by < 0 ? 2 : 1)) % 3); break;
  case kSeason: step(p.season, hd2d::kSeasonChoices); break;
  case kYear: if (p.season != hd2d::kSeason_Turns) return; step(p.year, 8); break;
  case kClock: step(p.clock, 3); break;
  case kSkyOn: flip(p.weather); break;
  case kSkyOften: p.weather_often = (p.weather_often + (by < 0 ? 2 : 0)) % 4 + 1; break;
  case kSkyRain: p.rain = (p.rain + (by < 0 ? 3 : 1)) % 4; break;
  case kSkyDark: p.weather_dark = (p.weather_dark + (by < 0 ? 3 : 1)) % 4; break;
  case kSkyWind: flip(p.weather_wind); break;
  case kSkyLightning: flip(p.lightning); break;
  case kSkyThunder: flip(p.thunder); break;
  case kSkySound: flip(p.rain_sound); break;
  case kSkyPuddles: flip(p.puddles); break;
  case kSkyNow: hd2d::WeatherSwitch(); return;
  case kLawn: step(p.lawn, 3); break;
  case kSand: step(p.sand, 3); break;
  case kTracks: step(p.tracks, 3); break;
  case kSeeLink: flip(p.see_link); break;
  case kFigure: { int &chosen = *LinkFigures_Chosen(), i = LinkFigures_Find(chosen); step(i, LinkFigures_Count()), chosen = LinkFigures_Id(i), LinkFigures_Use(i); break; }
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
  case kItems: flip(p.item_switch), ApplyRules(); break;
  case kItemOnX: flip(p.item_on_x); break;
  case kItemOnLR: flip(p.item_on_lr); break;
  case kExtendedInv: flip(p.extended_inventory), ApplyRules(); break;
  case kCheatsLife: flip(p.cheat_life); break;
  case kCheatsOneHit: flip(p.cheat_onehit); break;
  case kCheatsMagic: flip(p.cheat_magic); break;
  case kCheatsBombs: flip(p.cheat_bombs); break;
  case kCheatsArrows: flip(p.cheat_arrows); break;
  case kCheatsRupees: flip(p.cheat_rupees); break;
  case kCheatsClip: flip(p.cheat_clip); break;
  case kCheatsKill: flip(p.cheat_kill); break;
  case kCheatsRefill: flip(p.cheat_refill); break;
  case kCheatsKey: flip(p.cheat_key); break;
  case kGame: Hd2dLanguage_Step(by); return;
  case kLanguage: step(p.menu_language, kMenu_Count); break;
  case kAchievements: flip(p.achievements); break;
  case kDefaults: {
    if (by) return;
    const int menu = p.menu_language, full = p.fullscreen, game = p.game_language, aspect = p.aspect, refresh = p.high_refresh;
    const bool music = p.own_music != 0;
    const int window = p.window_h;
    int figures[3];  // the other files keep theirs
    memcpy(figures, p.figure_of, sizeof(figures));
    p = WithStart({ 1, 1, 1, 1, 1, 1, full, 128, menu, 100, 0, 0, 0, 0, {}, 0, 0, 0, 0, 1, 0, {}, 1, 2, 1, 1, 5, 4, game, 0, 1, 2, 0, 2, 1, 1, 1, 1, 1, 1, 1 });
    p.window_h = window;
    p.rules_set = p.rules_on = 0;  // back to zelda3.ini
    p.aspect = aspect;
    p.high_refresh = refresh;
    p.achievements = 1;
    p.item_on_x = p.item_on_lr = p.item_switch;
    if (!music) SwitchMusic();
    memcpy(p.figure_of, figures, sizeof(figures)), *LinkFigures_Chosen() = 0, LinkFigures_Use(0);
    SetPicture(0, true), SetPicture(1, false), SetPicture(2, true), SetPicture(3, false), hd2d::ClockSet(1), ApplyRules(), Hd2dAspect_Apply(), ResetControlKeys(), ResetControlButtons();
    break;
  }
  default: return;
  }
  Hd2dSettings_Save();
}
// The figures are called like their files. Those that come with the game have German names.
const char *FigureName(const char *file) {
  static const char *const kOurs[][2] = { { "Link-blond", "Link blond" }, { "Link-dunkelblond", "Link dark blond" }, { "Link-rotblond", "Link strawberry blond" }, { "Link-rotbraun", "Link auburn" } };
  for (auto &n : kOurs) if (!strcmp(file, n[0])) return Say(n);
  return file;
}
void ValueOf(int item, char *to, size_t size) {
  const Hd2dPrefs &p = g_hd2d_prefs;
  const char *const on = T("AN", "ON"), *const off = T("AUS", "OFF");
  const char *text = nullptr;
  to[0] = 0;
  if (item >= kPart && item < kPart + kHd2dFx_Count) text = !Hd2d_IsOn(2) ? "-" : Hd2d_Shows(item - kPart) ? on : off;
  else if (item >= kTune && item < kTune + 5) { snprintf(to, size, p.tv ? p.tune[item - kTune] ? "%+d" : "0" : "-", p.tune[item - kTune]); return; }
  else if (item >= kRule && item < kRule + 13) {
    const uint32 bit = kRuleBit[item - kRule];
    text = Needs(item) ? "-" : ((g_config.features0 & bit) != 0) != (bit == kFeatures0_DisableLowHealthBeep) ? on : off;
  }
  else switch (item) {
  case kView: text = Hd2d_IsOn(0) ? on : off; break;
  case kFull: text = p.fullscreen == 2 ? T("RANDLOS", "BORDERLESS") : p.fullscreen ? on : off; break;
  case kWindow: {
    int w, h;
    if (Hd2dWindow_Size(&w, &h)) { snprintf(to, size, "%dX%d", w, h); return; }
    text = "-";
    break;
  }
  case kVsync: text = p.vsync ? on : off; break;
  case kAspect: text = p.aspect == 0 ? "4:3" : p.aspect == 1 ? "16:9" : p.aspect == 2 ? "16:10" : "18:9"; break;
  case kHighRefresh: text = p.high_refresh ? on : off; break;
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
  case kWallAngle: snprintf(to, size, "%d", kHd2dWall_Most - p.wall_less - kHd2dWall_Least + 1); return;
  case kWallSteep: snprintf(to, size, p.wall_steep ? "%+d" : "%d", p.wall_steep); return;
  case kLens: snprintf(to, size, "%d", p.room_lens); return;
  case kCamera: text = p.camera ? on : off; break;
  case kSoft: text = p.soft ? on : off; break;
  case kSeamless: text = p.seamless ? on : off; break;
  case kGlow: text = Hd2d_IsOn(1) ? on : off; break;
  case kDay: text = hd2d::ClockMode() == 2 ? T("ECHTE UHRZEIT", "REAL TIME") : hd2d::ClockOn() ? on : off; break;
  case kSeason: {
    const int now = hd2d::SeasonNow();
    if (p.season >= hd2d::kSeason_Date && now >= 0) { snprintf(to, size, "%s: %s", p.season == hd2d::kSeason_Date ? T("NACH DATUM", "BY DATE") : T("IM WECHSEL", "IN TURN"), Say(kSeasonNames[now])); return; }
    text = p.season ? Say(kSeasonNames[(p.season - 1) & 3]) : off;
    break;
  }
  case kYear:
    if (p.season == hd2d::kSeason_Date) text = T("WIE IN ECHT", "AS IT REALLY DOES");
    else if (p.season != hd2d::kSeason_Turns) text = "-";
    else { const int m = hd2d::kYearMinutes[p.year]; snprintf(to, size, m == 60 ? T("1 STUNDE", "1 HOUR") : m > 60 ? T("%d STUNDEN", "%d HOURS") : T("%d MINUTEN", "%d MINUTES"), m > 60 ? m / 60 : m); return; }
    break;
  case kClock: text = p.clock == 1 ? hd2d::ClockOn() ? T("ZEIT IM SPIEL", "TIME IN THE GAME") : T("IMMER TAG", "ALWAYS DAY") : p.clock ? T("ECHTE UHRZEIT", "REAL TIME") : off; break;
  case kSkyOn: text = p.weather ? on : off; break;
  case kSkyOften: text = !p.weather ? "-" : p.weather_often == 1 ? T("SELTEN", "RARELY") : p.weather_often == 2 ? T("AB UND ZU", "NOW AND THEN") : p.weather_often == 3 ? T("OFT", "OFTEN") : T("DAUERREGEN", "ALL THE TIME"); break;
  case kSkyRain: text = !p.weather ? "-" : p.rain == 1 ? T("LEICHT", "LIGHT") : p.rain == 2 ? T("NORMAL", "MEDIUM") : p.rain ? T("STARK", "HEAVY") : T("NACH JAHRESZEIT", "BY SEASON"); break;
  case kSkyDark: text = !p.weather ? "-" : p.weather_dark == 1 ? T("WENIG", "A LITTLE") : p.weather_dark == 2 ? T("NORMAL", "MEDIUM") : p.weather_dark ? T("STARK", "VERY") : off; break;
  case kSkyWind: text = !p.weather ? "-" : p.weather_wind ? on : off; break;
  case kSkyLightning: text = !p.weather ? "-" : p.lightning ? on : off; break;
  case kSkyThunder: text = !p.weather ? "-" : p.thunder ? on : off; break;
  case kSkySound: text = !p.weather ? "-" : p.rain_sound ? on : off; break;
  case kSkyPuddles: text = !p.weather ? "-" : p.puddles ? on : off; break;
  case kSkyNow: text = !p.weather ? "-" : hd2d::WeatherWinter() ? T("NICHT IM WINTER", "NOT IN WINTER") : hd2d::WeatherRains() ? T("ES REGNET", "IT RAINS") : T("TROCKEN", "DRY"); break;
  case kLawn: text = p.lawn == 1 ? T("DEZENT", "SUBTLE") : p.lawn ? T("DICHT", "DENSE") : off; break;
  case kSand: text = p.sand == 1 ? T("DEZENT", "SUBTLE") : p.sand ? T("KR[FTIG", "STRONG") : off; break;
  case kTracks: text = p.tracks == 1 ? T("NUR IM SAND", "ONLY IN SAND") : p.tracks ? T("SAND UND GRAS", "SAND AND GRASS") : off; break;
  case kSeeLink: text = p.see_link ? on : off; break;
  case kFigure:
    if (const char *name = LinkFigures_Name(LinkFigures_Find(*LinkFigures_Chosen()))) { Capitals(FigureName(name), to, size); return; }
    text = LinkFigures_Count() > 1 ? "ORIGINAL" : T("KEINE DATEIEN", "NO FILES");
    break;
  case kHour: { const float h = hd2d::ClockHour(); snprintf(to, size, "%02d:%02d", (int)h % 24, (int)(h * 60) % 60); return; }
  case kRefine: text = p.refine ? kRefineNames[p.refine] : off; break;
  case kScan: text = p.scan == 1 ? "25%" : p.scan == 2 ? "50%" : p.scan ? T("VOLL", "FULL") : p.tube ? T("WIE R\\HRE", "LIKE THE TUBE") : off; break;
  case kGrey: text = p.grey ? on : off; break;
  case kToTube: case kTube: text = p.tube == 1 ? T("FLACH", "FLAT") : p.tube == 2 ? T("GEW\\LBT", "CURVED") : p.tube ? T("STARK GEW\\LBT", "VERY CURVED") : off; break;
  case kTubeShape: text = !p.tube ? "-" : p.tube_old ? "4:3" : T("GANZES BILD", "WHOLE PICTURE"); break;
  case kTubeFine: text = !p.tube ? "-" : p.tube_fine ? T("FEIN", "FINE") : T("KR[FTIG", "STRONG"); break;
  case kToTv: case kTv: text = p.tv ? Say(kTvNames[p.tv]) : off; break;
  case kVolume: snprintf(to, size, "%d%%", (p.volume * 100 + 64) / 128); return;
  case kPlaces: text = p.place_sound ? on : off; break;
  case kMusic: text = !MusicFiles() ? T("KEINE DATEIEN", "NO FILES") : p.own_music ? on : off; break;
  case kRumble: text = p.rumble ? on : off; break;
  case kItems: text = p.item_switch ? on : off; break;
  case kItemOnX: text = p.item_on_x ? on : off; break;
  case kItemOnLR: text = p.item_on_lr ? on : off; break;
  case kExtendedInv: text = p.extended_inventory ? on : off; break;
  case kCheatsLife: text = p.cheat_life ? on : off; break;
  case kCheatsOneHit: text = p.cheat_onehit ? on : off; break;
  case kCheatsMagic: text = p.cheat_magic ? on : off; break;
  case kCheatsBombs: text = p.cheat_bombs ? on : off; break;
  case kCheatsArrows: text = p.cheat_arrows ? on : off; break;
  case kCheatsRupees: text = p.cheat_rupees ? on : off; break;
  case kCheatsClip: text = p.cheat_clip ? on : off; break;
  case kCheatsKill: text = p.cheat_kill ? on : off; break;
  case kCheatsRefill: text = p.cheat_refill ? on : off; break;
  case kCheatsKey: text = p.cheat_key ? on : off; break;
  case kGame: text = Hd2dLanguage_Name(Hd2dLanguage_Now()); break;
  case kLanguage: text = Hd2dMenu_Name(p.menu_language); break;
  case kAchievements: text = p.achievements ? on : off; break;
  default: return;
  }
  snprintf(to, size, "%s", text);
}
void KeyText(int control, char *to, size_t size) { Capitals(SDL_GetKeyName(GetControlKey(control)), to, size); }
void ButtonText(int control, char *to, size_t size) {  // in the order of kGamepadBtn_*, by the names SDL gives them
  static const char *const kNames[] = { "A", "B", "X", "Y", "BACK", "GUIDE", "START", "L3", "R3", "LB", "RB", "D-UP", "D-DOWN", "D-LEFT", "D-RIGHT", "LT", "RT" };
  const int b = GetControlButton(control);
  snprintf(to, size, "%s", b >= 0 && b < 17 ? kNames[b] : "-");
}
}  // namespace

extern "C" void Hd2dSettings_Load(void) {
  Hd2dPrefs &p = g_hd2d_prefs;
  g_ini_features = g_config.features0;
  p.achievements = 1;
  p.item_switch = (g_config.features0 & kFeatures0_SwitchLR) != 0;
  p.item_on_x = p.item_on_lr = p.item_switch;  // as before, the keys follow the L/R switch
  p.extended_inventory = (g_config.features0 & kFeatures0_ExtendedInventory) != 0;
  p.fullscreen = g_config.fullscreen != 0;
  SDL_Locale *l = SDL_GetPreferredLocales();
  p.menu_language = Hd2dMenu_OfLocale(l ? l->language : nullptr);
  SDL_free(l);
  if (getenv("HD2D_DEV") && !getenv("KEEPSETTINGS")) {
    p.menu_language = getenv("MENU_LANGUAGE") ? atoi(getenv("MENU_LANGUAGE")) % kMenu_Count : kMenu_De, p.vsync = 0;
    return;
  }  // checks have nothing to do with what the player chose
  if (FILE *f = fopen(kFile, "r")) {
    char name[32];
    int v;
    while (fscanf(f, "%31s %d", name, &v) == 2) {
      int *const at[] = { &p.camera, &p.soft, &p.rumble, &p.place_sound, &p.own_music, &p.item_switch, &p.fullscreen };
      const char *const names[] = { "camera", "soft", "rumble", "places", "music", "items", "fullscreen" };
      for (int i = 0; i < 7; i++) if (!strcmp(name, names[i])) *at[i] = v != 0;
      if (!strcmp(name, "items_x")) p.item_on_x = v != 0;
      if (!strcmp(name, "items_lr")) p.item_on_lr = v != 0;
      if (!strcmp(name, "extended_inventory")) p.extended_inventory = v != 0;
      if (!strcmp(name, "cheat_life")) p.cheat_life = v != 0;
      if (!strcmp(name, "cheat_onehit")) p.cheat_onehit = v != 0;
      if (!strcmp(name, "cheat_magic")) p.cheat_magic = v != 0;
      if (!strcmp(name, "cheat_bombs")) p.cheat_bombs = v != 0;
      if (!strcmp(name, "cheat_arrows")) p.cheat_arrows = v != 0;
      if (!strcmp(name, "cheat_rupees")) p.cheat_rupees = v != 0;
      if (!strcmp(name, "cheat_clip")) p.cheat_clip = v != 0;
      if (!strcmp(name, "cheat_kill")) p.cheat_kill = v != 0;
      if (!strcmp(name, "cheat_refill")) p.cheat_refill = v != 0;
      if (!strcmp(name, "cheat_key")) p.cheat_key = v != 0;
      if (!strcmp(name, "german")) p.menu_language = v == 1 ? kMenu_De : v == 2 ? kMenu_Es : kMenu_En;  // from when there were two; 2 was Spanish here
      if (!strcmp(name, "menu_language")) p.menu_language = std::min(std::max(v, 0), kMenu_Count - 1);
      if (!strcmp(name, "aspect")) p.aspect = std::min(std::max(v, 0), 3);
      if (!strcmp(name, "high_refresh")) p.high_refresh = v != 0;
      if (!strcmp(name, "achievements")) p.achievements = v != 0;
      if (!strcmp(name, "fullscreen")) p.fullscreen = std::min(std::max(v, 0), kScreens - 1);
      if (!strcmp(name, "rules_set")) p.rules_set = v;
      if (!strcmp(name, "rules_on")) p.rules_on = v;
      if (!strcmp(name, "window")) p.window_h = std::min(std::max(v, 0), 4320);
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
      if (!strcmp(name, "seelink")) p.see_link = v != 0;
      if (!strcmp(name, "footprints")) p.tracks = std::min(std::max(v, 0), 2);
      if (!strcmp(name, "season")) p.season = std::min(std::max(v, 0), hd2d::kSeasonChoices - 1);
      if (!strcmp(name, "year")) p.year = std::min(std::max(v, 0), 7);
      {
        int *const sky[] = { &p.weather, &p.weather_often, &p.rain, &p.weather_dark, &p.weather_wind, &p.lightning, &p.thunder, &p.rain_sound, &p.puddles };
        for (int i = 0; i < 9; i++) if (!strcmp(name, kSkyKeys[i])) *sky[i] = std::min(std::max(v, i == 1 ? 1 : 0), i == 1 ? 4 : i == 2 || i == 3 ? 3 : 1);
      }
      if (!strcmp(name, "clock")) p.clock = std::min(std::max(v, 0), 2);
      if (!strcmp(name, "sandpaths")) p.sand = std::min(std::max(v, 0), 2);
      if (!strcmp(name, "shortgrass")) p.lawn = std::min(std::max(v, 0), 2);
      if (!strcmp(name, "figure")) p.figure_of[0] = p.figure_of[1] = p.figure_of[2] = v;  // from before every file had its own
      if (!strcmp(name, "figure_new")) p.figure = v;
      for (int i = 0; i < 3; i++) if (!strncmp(name, "figure_", 7) && name[7] == '1' + i && !name[8]) p.figure_of[i] = v;
      if (!strcmp(name, "vsync")) p.vsync = v != 0;
      if (!strcmp(name, "seamless")) p.seamless = v != 0;
      if (!strcmp(name, "angle")) p.angle = std::min(std::max(v, (int)kHd2dAngle_Least), (int)kHd2dAngle_Most) - kHd2dAngle_Usual;
      if (!strcmp(name, "walls")) p.wall_less = kHd2dWall_Most - std::min(std::max(v, (int)kHd2dWall_Least), (int)kHd2dWall_Most);
      if (!strcmp(name, "wall_steep")) p.wall_steep = std::min(std::max(v, (int)kHd2dSteep_Least), (int)kHd2dSteep_Most);
      if (!strcmp(name, "room_lens")) p.room_lens = std::min(std::max(v, 0), (int)kHd2dLens_Most);
      int tune;
      if (sscanf(name, "tune%d", &tune) == 1 && tune >= 0 && tune < 5) p.tune[tune] = std::min(std::max(v, -10), 10);
      if (!strcmp(name, "view")) SetPicture(0, v != 0);
      if (!strcmp(name, "filters")) SetPicture(1, v != 0);
      if (!strcmp(name, "effects")) SetPicture(2, v != 0);
      for (int i = 0; i < kHd2dFx_Count; i++) if (!strcmp(name, kEffectKeys[i])) p.effects_off = (p.effects_off & ~(1 << i)) | (v == 0) << i;
      if (!strcmp(name, "fps")) SetPicture(3, v != 0);
      int k;
      if (sscanf(name, "key%d", &k) == 1 && k >= 0 && k < 12) SetControlKey(k, v);
      if (sscanf(name, "pad%d", &k) == 1 && k >= 0 && k < kPadControls) SetControlButton(k, v);
    }
    fclose(f);
  }
  // Without a saved choice, keep the aspect ratio that zelda3.ini asked for.
  {
    const int h = g_config.extend_y ? 240 : 224;
    int best = abs((int)g_config.extended_aspect_ratio);
    p.aspect = 0;
    for (int i = 1; i < 4; i++) {
      const int widths[3] = { 16 * h / 9, 16 * h / 10, 18 * h / 9 };
      const int want = UintMin((widths[i - 1] - 256) / 2, kPpuExtraLeftRight);
      const int d = abs((int)g_config.extended_aspect_ratio - want);
      if (d < best) best = d, p.aspect = i;
    }
  }
  Hd2d_NoNotice();
  ApplyRules();
  Hd2dAspect_Apply();
  Hd2dSettings_MusicAgain();
}

extern "C" void Hd2dSettings_MusicAgain(void) {
  g_music = -1;
  if (!g_config.enable_msu && g_hd2d_prefs.own_music) g_config.enable_msu = MusicFiles();
  else if (!g_hd2d_prefs.own_music) g_config.enable_msu = 0;
  if (MusicFiles()) g_config.audio_freq = MusicFiles() == kMsuEnabled_Opuz ? 48000 : 44100;  // these files only sound right with it
}
extern "C" int Hd2dSettings_Tracks(void) {
  int many = 0;
  for (int i = 1; i < 128; i++)
    for (const char *end : { "pcm", "opuz" }) {
      char name[600];
      snprintf(name, sizeof(name), "%s%d.%s", g_config.msu_path ? g_config.msu_path : "msu/alttp_msu-", i, end);
      if (FILE *f = fopen(name, "rb")) { fclose(f), many++; break; }
    }
  return many;
}

extern "C" void Hd2dSettings_Save(void) {
  if (getenv("HD2D_DEV") && !getenv("KEEPSETTINGS")) return;
  FILE *f = fopen(kFile, "w");
  if (!f) return;
  const Hd2dPrefs &p = g_hd2d_prefs;
  fprintf(f, "view %d\nfilters %d\neffects %d\nfps %d\n", Hd2d_IsOn(0), Hd2d_IsOn(1), Hd2d_IsOn(2), Hd2d_IsOn(3));
  fprintf(f, "camera %d\nsoft %d\nrumble %d\nplaces %d\nmusic %d\nitems %d\nitems_x %d\nitems_lr %d\nextended_inventory %d\nfullscreen %d\nmenu_language %d\nvolume %d\nsharp %d\n", p.camera, p.soft, p.rumble, p.place_sound, p.own_music, p.item_switch, p.item_on_x, p.item_on_lr, p.extended_inventory, p.fullscreen, p.menu_language, p.volume, p.sharp);
  fprintf(f, "window %d\n", p.window_h);
  if (p.rules_set) fprintf(f, "rules_set %d\nrules_on %d\n", p.rules_set, p.rules_on);
  fprintf(f, "refine %d\ntv %d\nscan %d\ngrey %d\ntube %d\ntube_old %d\ntube_fine %d\n", p.refine, p.tv, p.scan, p.grey, p.tube, p.tube_old, p.tube_fine);
  fprintf(f, "footprints %d\nshortgrass %d\nsandpaths %d\nclock %d\nseason %d\nyear %d\n", p.tracks, p.lawn, p.sand, p.clock, p.season, p.year);
  const int sky[] = { p.weather, p.weather_often, p.rain, p.weather_dark, p.weather_wind, p.lightning, p.thunder, p.rain_sound, p.puddles };
  for (int i = 0; i < 9; i++) fprintf(f, "%s %d\n", kSkyKeys[i], sky[i]);
  fprintf(f, "angle %d\n", kHd2dAngle_Usual + p.angle);
  fprintf(f, "walls %d\n", kHd2dWall_Most - p.wall_less);
  fprintf(f, "wall_steep %d\nroom_lens %d\n", p.wall_steep, p.room_lens);
  fprintf(f, "seelink %d\nfigure_new %d\nfigure_1 %d\nfigure_2 %d\nfigure_3 %d\n", p.see_link, p.figure, p.figure_of[0], p.figure_of[1], p.figure_of[2]);
  fprintf(f, "vsync %d\nseamless %d\naspect %d\nhigh_refresh %d\n", p.vsync, p.seamless, p.aspect, p.high_refresh);
  fprintf(f, "achievements %d\n", p.achievements);
  fprintf(f, "cheat_life %d\ncheat_onehit %d\ncheat_magic %d\ncheat_bombs %d\ncheat_arrows %d\ncheat_rupees %d\ncheat_clip %d\ncheat_kill %d\ncheat_refill %d\ncheat_key %d\n", p.cheat_life, p.cheat_onehit, p.cheat_magic, p.cheat_bombs, p.cheat_arrows, p.cheat_rupees, p.cheat_clip, p.cheat_kill, p.cheat_refill, p.cheat_key);
  for (int i = 0; i < kHd2dFx_Count; i++) if (p.effects_off >> i & 1) fprintf(f, "%s 0\n", kEffectKeys[i]);
  if (p.game_language >= 0) fprintf(f, "game_language %d\n", p.game_language);
  for (int i = 0; i < 5; i++) fprintf(f, "tune%d %d\n", i, p.tune[i]);
  for (int i = 0; i < 12; i++) if (ControlKeyChanged(i)) fprintf(f, "key%d %d\n", i, GetControlKey(i));
  for (int i = 0; i < kPadControls; i++) if (ControlButtonChanged(i)) fprintf(f, "pad%d %d\n", i, GetControlButton(i));
  fclose(f);
}

extern "C" void Hd2dSettings_Ask(void) {
  if (g_open) g_open = false; else g_ask = true;
}

extern "C" bool Hd2dSettings_Open(void) {
  if (g_ask && !g_zenv.ppu->forcedBlank && g_zenv.ppu->brightness >= 12) g_ask = false, g_open = true, g_sure = false, g_page = g_row = 0, g_wait = -1, g_taken = 0;
  return g_open;
}

extern "C" bool Hd2dSettings_WantsButton(void) { return g_open && g_page == kPadList && g_wait >= 0; }
extern "C" void Hd2dSettings_Button(int button) {
  if (button == kGamepadBtn_L3 || button == kGamepadBtn_Guide) { g_wait = -1, g_taken = 0; return; }  // these leave it as it is
  if (g_wait >= 12 && GetControlButton(g_wait) == button) button = -1;  // its own button once more: free again
  g_taken = !SetControlButton(g_wait, button);
  if (!g_taken) g_wait = -1, Hd2dSettings_Save();
}

extern "C" void Hd2dSettings_Key(int key, int cmd) {
  if (g_page == kPadList && g_wait >= 0) {
    if (key == SDLK_ESCAPE) g_wait = -1, g_taken = 0;
    return;
  }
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
  if (Slots()) {  // two rows of five
    const bool save = g_page == kSavePage, sure = g_sure;
    char when[24];
    g_sure = false;
    if (is(SDLK_LEFT, 2)) g_row = (g_row + rows - 1) % rows;
    else if (is(SDLK_RIGHT, 3)) g_row = (g_row + 1) % rows;
    else if (is(SDLK_UP, 0) || is(SDLK_DOWN, 1)) g_row = (g_row + 5) % rows;
    else if (key == SDLK_ESCAPE || cmd == kKeys_Settings || (cmd && c == 7)) Back();
    else if (is(SDLK_RETURN, 5) || (cmd && c == 6) || key == SDLK_KP_ENTER || key == SDLK_SPACE) {
      const bool used = Hd2dStates_Time(g_row, when, sizeof(when));
      if (save && used && !sure) g_sure = true;
      else if (save || used) Hd2dStates_Ask(save, g_row), g_open = false;
    }
    return;
  }
  auto move = [&](int by) {
    do g_row = (g_row + rows + by) % rows; while (!Binding() && Heading(page.item[g_row]));
  };
  g_taken = 0;
  if (is(SDLK_UP, 0)) move(-1);
  else if (is(SDLK_DOWN, 1)) move(1);
  else if (key == SDLK_ESCAPE || cmd == kKeys_Settings || (cmd && c == 7)) Back();
  else if (is(SDLK_LEFT, 2) || is(SDLK_RIGHT, 3)) {
    if (!Binding()) Change(page.item[g_row], is(SDLK_LEFT, 2) ? -1 : 1);
  } else if (is(SDLK_RETURN, 5) || (cmd && c == 6) || key == SDLK_KP_ENTER || key == SDLK_SPACE) {
    if (!Binding()) Change(page.item[g_row], 0);
    else if (g_row == BindRows()) Back();
    else if (g_page == kPadList || key) g_wait = g_row;
  }
}

extern "C" void Hd2dSettings_Draw(unsigned *pixels, int width, int height, int red_shift) {
  Hd2dStates_NoPlaces();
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
  const PageOf &page = kPage[g_page];
  if (Slots()) {  // the chosen slot large, all ten below it
    const int w = 252, h = 216, x0 = (width - w) / 2, y0 = (height - h) / 2;
    frame(x0, y0, w, h, 14);
    auto middle = [&](int x, int y, const char *text, unsigned ink) { hd2d::Text(pixels, width, x - hd2d::TextWidth(text) / 2, y, text, ink); };
    auto box = [&](int x, int y, int bw, int bh, unsigned rim) {  // a frame around a place for a picture
      for (int v = -1; v <= bh; v++)
        for (int u = -1; u <= bw; u++) pixels[(y + v) * width + x + u] = u < 0 || v < 0 || u == bw || v == bh ? rim : colour(0, 0, 0);
    };
    middle(x0 + w / 2, y0 + 4, Say(page.title), bright);
    char when[24], line[128];
    const bool used = Hd2dStates_Time(g_row, when, sizeof(when));
    const int bx = x0 + (w - 160) / 2, by = y0 + 19;
    box(bx, by, 160, 90, gold);
    if (!Hd2dStates_Place(g_row, pixels, width, bx, by, 160, 90, red_shift))
      middle(bx + 80, by + 41, used ? T("KEIN BILD", "NO PICTURE") : T("LEER", "EMPTY"), grey);
    snprintf(line, sizeof(line), "F%d   %s", g_row + 1, used ? when : T("LEER", "EMPTY"));
    middle(x0 + w / 2, by + 95, line, white);
    for (int i = 0; i < kHd2dStates; i++) {
      const int x = x0 + 6 + i % 5 * 49, y = y0 + 129 + i / 5 * 37;
      const bool here = i == g_row, full = Hd2dStates_Time(i, when, sizeof(when));
      box(x, y, 44, 25, here ? bright : full ? grey : bar);
      if (here) for (int u = -2; u < 46; u++) pixels[(y - 2) * width + x + u] = pixels[(y + 26) * width + x + u] = bright;
      if (!Hd2dStates_Place(i, pixels, width, x, y, 44, 25, red_shift)) middle(x + 22, y + 10, full ? "?" : "-", grey);
      snprintf(line, sizeof(line), "F%d", i + 1);
      middle(x + 22, y + 29, line, here ? white : grey);
    }
    const bool save = g_page == kSavePage;
    const char *help = g_sure ? T("NOCHMAL: [BERSCHREIBEN", "ONCE MORE: OVERWRITE") : save ? T("ENTER: SPEICHERN   ESC: ZUR]CK", "ENTER: SAVE   ESC: BACK") : T("ENTER: LADEN   ESC: ZUR]CK", "ENTER: LOAD   ESC: BACK");
    middle(x0 + w / 2, y0 + h - 10, help, g_sure ? bright : colour(0x80, 0x80, 0x90));
    return;
  }
  const int here_item = Binding() ? -1 : page.item[g_row];
  // The bars lie at the lower edge, or at the upper one where Link would be below them.
  const bool above = (main_module_index == 7 || main_module_index == 9) && (int16)(link_y_coord - BG2VOFS_copy2) > 136;
  if (!page.low && here_item >= 0 && Live(here_item) && g_turned && SDL_GetTicks() + 1 - g_turned < 1800) {  // only a narrow bar, or nobody sees what changes
    const int item = here_item;
    const bool slides = item == kAngle || item == kWallAngle || item == kWallSteep || item == kLens;
    const int w = 184, h = slides ? 27 : 17, x0 = (width - w) / 2, y0 = above ? 4 : height - h - 4, most = item == kWallAngle ? kHd2dWall_Most - kHd2dWall_Least : item == kWallSteep ? kHd2dSteep_Most - kHd2dSteep_Least : item == kLens ? (int)kHd2dLens_Most : kHd2dAngle_Most - kHd2dAngle_Least,
      at = item == kWallAngle ? most - g_hd2d_prefs.wall_less : item == kWallSteep ? g_hd2d_prefs.wall_steep - kHd2dSteep_Least : item == kLens ? g_hd2d_prefs.room_lens : kHd2dAngle_Usual + g_hd2d_prefs.angle - kHd2dAngle_Least;
    frame(x0, y0, w, h, 0);
    char value[96], name[96];
    ValueOf(here_item, value, sizeof(value));
    snprintf(name, sizeof(name), "%s", Say(kEntries[here_item].name));
    if (char *dots = strstr(name, "...")) *dots = 0;
    hd2d::Text(pixels, width, x0 + 9, y0 + 5, name, white);
    hd2d::Text(pixels, width, x0 + w - 9 - hd2d::TextWidth(value), y0 + 5, value, bright);
    if (!slides) return;
    const int long_ = w - 20, knob = at * (long_ - 4) / most, usual = (item == kWallAngle ? kHd2dWall_Start - kHd2dWall_Least : item == kWallSteep ? -kHd2dSteep_Least : item == kLens ? (int)kHd2dLens_Start : kHd2dAngle_Start - kHd2dAngle_Least) * (long_ - 4) / most;
    for (int x = 0; x < long_; x++) for (int y = 18; y < 20; y++) pixels[(y0 + y) * width + x0 + 10 + x] = x < knob ? gold : bar;
    for (int y = 21; y < 23; y++) for (int x = 1; x < 3; x++) pixels[(y0 + y) * width + x0 + 10 + usual + x] = grey;  // a mark below the usual one
    for (int y = 16; y < 22; y++) for (int x = 0; x < 4; x++) pixels[(y0 + y) * width + x0 + 10 + knob + x] = bright;
    return;
  }
  if (page.low) {  // what a filter or an effect does has to be seen
    const int count = page.count;
    const int w = 248, h = 60, x0 = (width - w) / 2, y0 = above ? 4 : height - h - 4;
    frame(x0, y0, w, h, 14);
    hd2d::Text(pixels, width, x0 + (w - hd2d::TextWidth(Say(page.title))) / 2, y0 + 4, Say(page.title), bright);
    for (int x = 1; x < w - 1; x++) pixels[(y0 + 46) * width + x0 + x] = gold;
    for (int k = -1; k <= 1; k++) {
      const int i = page.item[(g_row + k + count) % count], y = y0 + 26 + k * 10;
      char value[96], shown[128];
      ValueOf(i, value, sizeof(value));
      if (!k) for (int v = -2; v < 9; v++) for (int x = 4; x < w - 4; x++) pixels[(y + v) * width + x0 + x] = bar;
      const bool opens = PageBehind(i) >= 0;
      snprintf(shown, sizeof(shown), !k && !opens && value[0] && strcmp(value, "-") ? "< %s >" : "%s", value);
      hd2d::Text(pixels, width, x0 + 10, y, Say(kEntries[i].name), Heading(i) ? gold : k ? grey : white);
      hd2d::Text(pixels, width, x0 + w - 10 - hd2d::TextWidth(shown), y, shown, k ? grey : bright);
    }
    const char *does = Needs(here_item);
    if (!does) does = PageBehind(here_item) >= 0 && here_item != kToTube && here_item != kToTv ? "" : Say(kEntries[here_item].help);
    hd2d::Text(pixels, width, x0 + (w - hd2d::TextWidth(does)) / 2, y0 + 50, does, grey);
    return;
  }
  const bool keys = Binding(), pad = g_page == kPadList;
  const int rows = page.count, step = 10, w = 224, h = rows * step + 32, x0 = (width - w) / 2, y0 = g_page == kTimePage || g_page == kSkyPage ? height - h - 6 : (height - h) / 2;  // the seasons change behind it, Link stays in sight
  frame(x0, y0, w, h, 14);
  hd2d::Text(pixels, width, x0 + (w - hd2d::TextWidth(Say(page.title))) / 2, y0 + 4, Say(page.title), bright);
  for (int i = 0; i < rows; i++) {
    const int y = y0 + 19 + i * step;
    const bool here = i == g_row;
    char value[96] = "";
    if (!keys) ValueOf(page.item[i], value, sizeof(value));
    else if (i < BindRows()) pad ? ButtonText(i, value, sizeof(value)) : KeyText(i, value, sizeof(value));
    if (here) for (int k = -2; k < 9; k++) for (int x = 4; x < w - 4; x++) pixels[(y + k) * width + x0 + x] = bar;
    if (here && g_wait >= 0) snprintf(value, sizeof(value), "%s", g_taken ? T("SCHON BELEGT", "ALREADY USED") : pad ? T("KNOPF DR]CKEN", "PRESS A BUTTON") : T("TASTE DR]CKEN", "PRESS A KEY"));
    hd2d::Text(pixels, width, x0 + 10, y, keys ? i >= BindRows() ? Say(kControls[12]) : i >= 12 ? Say(kBesides[i - 12]) : Say(kControls[i]) : Say(kEntries[page.item[i]].name), here ? white : grey);
    hd2d::Text(pixels, width, x0 + w - 10 - hd2d::TextWidth(value), y, value, here ? bright : grey);
  }
  const char *told = Hd2d_TextShown(), *help = told;
  if (!help) {
    if (keys) help = g_wait >= 0 ? pad ? T("L3: DOCH NICHT", "L3: KEEP IT") : T("ESC: DOCH NICHT", "ESC: KEEP IT") : pad ? T("BEST[TIGEN: NEUER KNOPF  ESC: ZUR]CK", "CONFIRM: NEW BUTTON   ESC: BACK") : T("ENTER: NEUE TASTE   ESC: ZUR]CK", "ENTER: NEW KEY   ESC: BACK");
    else if (here_item == kGame) help = Hd2dLanguage_Others() ? T("WEITERE: ROM INS FENSTER ZIEHEN", "MORE: DROP A ROM ONTO THE WINDOW") : T("ANDERE: ROM INS FENSTER ZIEHEN", "OTHERS: DROP A ROM ONTO THE WINDOW");
    else if (g_page == kRulesPage && here_item >= kRule) help = Needs(here_item) ? Needs(here_item) : Say(kEntries[here_item].help);
    else if (g_page == kMain) help = T("ENTER: \\FFNEN   ESC: SCHLIESSEN", "ENTER: OPEN   ESC: CLOSE");
    else if (PageBehind(here_item) >= 0) help = T("ENTER: \\FFNEN   ESC: ZUR]CK", "ENTER: OPEN   ESC: BACK");
    else help = T("PFEILE: [NDERN   ESC: ZUR]CK", "ARROWS: CHANGE   ESC: BACK");
  }
  hd2d::Text(pixels, width, x0 + (w - hd2d::TextWidth(help)) / 2, y0 + h - 10, help, colour(0x80, 0x80, 0x90));
}
