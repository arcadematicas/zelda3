#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL.h>
#include "src/config.h"
#include "src/assets.h"
#include "src/util.h"
#include "src/variables.h"
#include "src/zelda_rtl.h"
#include "hd2d/first_start.h"
#include "hd2d/hd2d.h"
#include "hd2d/language.h"
#include "hd2d/settings.h"

// Those that assets/util.py knows. The numbers are kept in the settings of the player: add new ones only at the end.
static const struct { const char *code, *sum, *name, *de, *en; } kLanguages[kLanguage_Count] = {
  { "us", "6D4F10A8B10E10DBE624CB23CF03B88BB8252973", "ENGLISH", "ENGLISCH", "ENGLISH" },
  { "de", "2E62494967FB0AFDF5DA1635607F9641DF7C6559", "DEUTSCH", "DEUTSCH", "GERMAN" },
  { "fr", "229364A1B92A05167CD38609B1AA98F7041987CC", "FRANCAIS", "FRANZ\\SISCH", "FRENCH" },
  { "fr-c", "C1C6C7F76FFF936C534FF11F87A54162FC0AA100", "FRANCAIS (CA)", "FRANZ\\SISCH", "FRENCH" },
  { "en", "7C073A222569B9B8E8CA5FCB5DFEC3B5E31DA895", "ENGLISH (EU)", "ENGLISCH (EU)", "ENGLISH (EU)" },
  { "es", "461FCBD700D1332009C0E85A7A136E2A8E4B111E", "ESPANOL", "SPANISCH", "SPANISH" },
  { "pl", "3C4D605EEFDA1D76F101965138F238476655B11D", "POLSKI", "POLNISCH", "POLISH" },
  { "pt", "D0D09ED41F9C373FE6AFDCCAFBF0DA8C88D3D90D", "PORTUGUES", "PORTUGIESISCH", "PORTUGUESE" },
  { "redux", "B2A07A59E64C498BC1B2F28728F9BF4014C8D582", "ENGLISH REDUX", "ENGLISCH REDUX", "ENGLISH REDUX" },
  { "nl", "FA8ADFDBA2697C9A54D583A1284A22AC764C7637", "NEDERLANDS", "NIEDERL[NDISCH", "DUTCH" },
  { "sv", "43CD3438469B2C3FE879EA2F410B3EF3CB3F1CA4", "SVENSKA", "SCHWEDISCH", "SWEDISH" },
};
static const char kRedux2[] = "9325C22EB0A2A1F0017157C8B620BC3A605CEDE1";  // there are two of this one

static MemBlk g_files[kLanguage_Count];
static int g_now, g_wanted;

static const char *T(const char *de, const char *en, const char *es) { return g_hd2d_prefs.german == 1 ? de : g_hd2d_prefs.german == 2 ? es : en; }

int Hd2dLanguage_OfRom(const char *path) {
  char sum[41];
  if (!Hd2dRom_Sum(path, sum)) return kLanguage_Unreadable;
  for (int i = 0; i < kLanguage_Count; i++) if (!strcmp(sum, kLanguages[i].sum)) return i;
  return !strcmp(sum, kRedux2) ? 8 : kLanguage_None;
}
const char *Hd2dLanguage_Name(int language) { return kLanguages[language].name; }

void Hd2dLanguage_File(int language, char *to, size_t size) {
  const char *code = kLanguages[language].code;
  snprintf(to, size, "zelda3_language_%s.dat", !strcmp(code, "fr-c") ? "fr_c" : code);
}

static void Load(int language) {
  char name[64];
  Hd2dLanguage_File(language, name, sizeof(name));
  size_t size = 0;
  uint8 *data = ReadWholeFile(name, &size);
  if (!data) return;
  static const char kSign[] = "Zelda3 language 1";
  const MemBlk all = { data, size }, sign = FindIndexInMemblk(all, 0), texts = FindIndexInMemblk(all, 2), letters = FindIndexInMemblk(all, 3);
  if (sign.size == sizeof(kSign) - 1 && !memcmp(sign.ptr, kSign, sign.size) && FindIndexInMemblk(FindIndexInMemblk(texts, 1), 396).ptr &&
      FindIndexInMemblk(letters, 0).size == 0x1000 && FindIndexInMemblk(letters, 1).size >= 99 && FindIndexInMemblk(all, 4).size == 1)
    g_files[language] = all;  // what was there before is not freed, a text may still be on the screen
  else fprintf(stderr, "%s is damaged\n", name), free(data);
}

static bool InAssets(int language) {  // the old way: restool.py --languages=
  const size_t n = strlen(kLanguages[language].code);
  for (int i = 1; ; i++) {
    const MemBlk m = kDialogueMap(i);
    if (!m.ptr) return false;
    const MemBlk name = FindIndexInMemblk(m, 0);
    if (name.size == n && !memcmp(name.ptr, kLanguages[language].code, n)) return true;
  }
}

bool Hd2dLanguage_Has(int language) { return !language || g_files[language].ptr || InAssets(language); }
bool Hd2dLanguage_Others(void) {
  for (int i = 1; i < kLanguage_Count; i++) if (Hd2dLanguage_Has(i)) return true;
  return false;
}
int Hd2dLanguage_Now(void) { return g_wanted; }

static void Use(int language) {
  g_now = language;
  const MemBlk all = g_files[language];
  if (all.ptr) {
    g_zenv.dialogue_blk = FindIndexInMemblk(all, 2);
    g_zenv.dialogue_font_blk = FindIndexInMemblk(all, 3);
    g_zenv.dialogue_flags = FindIndexInMemblk(all, 4).ptr[0];
  } else ZeldaSetLanguage(language ? kLanguages[language].code : NULL);
}

void Hd2dLanguage_Choose(int language) {
  g_wanted = g_hd2d_prefs.game_language = language;
  Hd2dSettings_Save();
}

void Hd2dLanguage_Step(int by) {
  int i = g_wanted;
  do i = (i + (by < 0 ? kLanguage_Count - 1 : 1)) % kLanguage_Count; while (!Hd2dLanguage_Has(i));
  if (i != g_wanted) Hd2dLanguage_Choose(i);
}

void Hd2dLanguage_Start(void) {
  for (int i = 1; i < kLanguage_Count; i++) Load(i);
  int language = g_hd2d_prefs.game_language;
  if (getenv("GAME_LANGUAGE")) language = atoi(getenv("GAME_LANGUAGE"));  // for checks
  if (language < 0 && g_config.language)  // from zelda3.ini
    for (int i = 0; i < kLanguage_Count; i++) if (!strcmp(kLanguages[i].code, g_config.language)) language = i;
  g_wanted = language > 0 && language < kLanguage_Count && Hd2dLanguage_Has(language) ? language : 0;
  Use(g_wanted);
}

static char g_paths[8][2048];
static int g_waiting, g_making = -1;
static SDL_atomic_t g_done;  // 1: good, 2: not

static int MakeIt(void *path) {
  char name[64];
  Hd2dLanguage_File(g_making, name, sizeof(name));
  const bool good = Hd2dRom_Make(path, name);
  SDL_AtomicSet(&g_done, good ? 1 : 2);
  return 0;
}

void Hd2dLanguage_Drop(const char *path) {
  if (g_waiting < 8) snprintf(g_paths[g_waiting++], sizeof(g_paths[0]), "%s", path);
}

void Hd2dLanguage_Frame(void) {
  char text[48];
  // A text on the screen was made for the old letters.
  if (g_now != g_wanted && main_module_index != 14 && main_module_index != 20) Use(g_wanted);
  if (g_making >= 0) {
    const int done = SDL_AtomicGet(&g_done);
    if (!done) return;
    const int language = g_making;
    g_making = -1;
    if (done == 1) Load(language);
    if (done == 1 && g_files[language].ptr) {
      Hd2dLanguage_Choose(language);
      if (g_now == language) g_now = -1;  // the same once more, from the new file
      snprintf(text, sizeof(text), "%s%s", T("SPRACHE DES SPIELS: ", "LANGUAGE OF THE GAME: ", "IDIOMA DEL JUEGO: "), kLanguages[language].name);
      Hd2d_ShowText(text);
    } else Hd2d_ShowText(T("NICHT GEKLAPPT. SIEHE FIRST_START.LOG", "DID NOT WORK. SEE FIRST_START.LOG", "DID NOT WORK. SEE FIRST_START.LOG"));
    return;
  }
  if (!g_waiting) return;
  static char path[2048];
  memcpy(path, g_paths[0], sizeof(path));
  memmove(g_paths[0], g_paths[1], sizeof(g_paths[0]) * 7), g_waiting--;
  const int language = Hd2dLanguage_OfRom(path);
  if (language > 0) {
    g_making = language, SDL_AtomicSet(&g_done, 0);
    SDL_Thread *t = SDL_CreateThread(MakeIt, "language", path);
    if (!t) { SDL_AtomicSet(&g_done, 2); return; }
    SDL_DetachThread(t);
    snprintf(text, sizeof(text), T("%s WIRD HINZUGEF]GT", "ADDING %s", "ANADIENDO %s"), kLanguages[language].name);
    Hd2d_ShowText(text);
  } else
    Hd2d_ShowText(language == kLanguage_Usa ? T("DIESE FASSUNG IST SCHON IM SPIEL", "THIS VERSION IS IN THE GAME ALREADY", "THIS VERSION IS IN THE GAME ALREADY") :
                  language == kLanguage_None ? T("DIESE DATEI KENNT DAS SPIEL NICHT", "THE GAME DOES NOT KNOW THIS FILE", "THE GAME DOES NOT KNOW THIS FILE") : T("DIE DATEI L[SST SICH NICHT LESEN", "THE FILE CANNOT BE READ", "THE FILE CANNOT BE READ"));
}
