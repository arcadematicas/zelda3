#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <io.h>
#else
#include <dirent.h>
#endif
#include "hd2d/figures.h"
#include "hd2d/settings.h"
#include "src/zelda_rtl.h"
#include "src/variables.h"
#include "src/assets.h"
#include "src/load_gfx.h"
#include "src/util.h"
#include "snes/ppu.h"

enum { kMost = 32, kPixels = 0x7000, kColours = 60 };
typedef struct Figure {
  char name[64];
  uint8 pixels[kPixels];
  uint16 colours[kColours], gloves[2];  // green, blue, red mail, rabbit
} Figure;
static Figure *g_figures[kMost];  // the first is the original
static int g_count, g_now;

static void Add(const char *file) {
  const size_t n = strlen(file);
  if (g_count >= kMost || n < 6 || n - 5 >= sizeof(((Figure*)0)->name) || (strcmp(file + n - 5, ".zspr") && strcmp(file + n - 5, ".ZSPR"))) return;
  char path[300];
  snprintf(path, sizeof(path), "figuren/%s", file);
  size_t length = 0;
  uint8 *d = ReadWholeFile(path, &length);
  if (!d) return;
  if (length >= 27 && !memcmp(d, "ZSPR", 4)) {
    const uint32 at = DWORD(d[9]), colours = DWORD(d[15]);
    if (WORD(d[13]) == kPixels && WORD(d[19]) >= 124 && (uint64)at + kPixels <= length && (uint64)colours + 124 <= length) {
      Figure *f = calloc(1, sizeof(Figure));
      memcpy(f->name, file, n - 5);
      memcpy(f->pixels, d + at, kPixels), memcpy(f->colours, d + colours, 120), memcpy(f->gloves, d + colours + 120, 4);
      int i = g_count++;
      for (; i > 1 && strcmp(g_figures[i - 1]->name, f->name) > 0; i--) g_figures[i] = g_figures[i - 1];
      g_figures[i] = f;
    }
  }
  free(d);
}

bool LinkFigures_Fits(const char *path) {
  size_t length = 0;
  uint8 *d = ReadWholeFile(path, &length);
  const bool good = d && length >= 27 && !memcmp(d, "ZSPR", 4) && WORD(d[13]) == kPixels && WORD(d[19]) >= 124 &&
                    (uint64)DWORD(d[9]) + kPixels <= length && (uint64)DWORD(d[15]) + 124 <= length;
  free(d);
  return good;
}

void LinkFigures_Load(void) {
  if (g_count || kLinkGraphics_SIZE != kPixels || kPalette_ArmorAndGloves_SIZE != 150) return;
  Figure *f = g_figures[g_count++] = calloc(1, sizeof(Figure));
  memcpy(f->pixels, kLinkGraphics, kPixels), memcpy(f->colours, kPalette_ArmorAndGloves, 120), memcpy(f->gloves, kGlovesColor, 4);
#ifdef _WIN32
  struct _finddata_t e;
  intptr_t h = _findfirst("figuren/*.zspr", &e);
  if (h != -1) { do Add(e.name); while (!_findnext(h, &e)); _findclose(h); }
#else
  DIR *dir = opendir("figuren");
  if (dir) { for (struct dirent *e; (e = readdir(dir)) != NULL; ) Add(e->d_name); closedir(dir); }
#endif
}

int LinkFigures_Count(void) { return g_count ? g_count : 1; }
const char *LinkFigures_Name(int i) { return i > 0 && i < g_count ? g_figures[i]->name : NULL; }
int LinkFigures_Id(int i) {
  if (i <= 0 || i >= g_count) return 0;
  uint32 h = 2166136261u;
  for (const char *c = g_figures[i]->name; *c; c++) h = (h ^ (uint8)*c) * 16777619u;
  h &= 0x7fffffff;
  return h ? h : 1;
}
int LinkFigures_Find(int id) {
  for (int i = 1; id && i < g_count; i++) if (LinkFigures_Id(i) == id) return i;
  return 0;
}

// Wherever the colours of any figure are, those of this one go. The colour of the gloves is a matter of its own.
static void Recolour(uint16 *p, const Figure *to) {
  for (int i = 0; i < g_count; i++) for (int mail = 0; mail < 4; mail++) {
    const uint16 *from = g_figures[i]->colours + mail * 15;
    if (memcmp(p, from, 12 * 2) || memcmp(p + 13, from + 13, 2 * 2)) continue;
    uint16 hand = to->colours[mail * 15 + 12];
    for (int g = 0; g < 2; g++) if (p[12] != from[12] && p[12] == g_figures[i]->gloves[g]) hand = to->gloves[g];
    memcpy(p, to->colours + mail * 15, 15 * 2), p[12] = hand;
    return;
  }
}
static void RecolourAll(int at, const Figure *to) {
  Recolour(aux_palette_buffer + at, to), Recolour(main_palette_buffer + at, to), Recolour(g_zenv.ppu->cgram + at, to);
}

static bool AtFiles(void) { return main_module_index >= 1 && main_module_index <= 3; }  // to choose one, to copy, to erase

void LinkFigures_Use(int i) {
  if (!g_count) return;
  if (i < 0 || i >= g_count) i = 0;
  const Figure *f = g_figures[i];
  g_now = i;
  memcpy((void*)kLinkGraphics, f->pixels, kPixels), memcpy((void*)kPalette_ArmorAndGloves, f->colours, 120), memcpy(kGlovesColor, f->gloves, 4);
  if (!g_zenv.ppu) return;
  if (AtFiles()) return;  // there every file has its own, see LinkFigures_Frame
  RecolourAll(0xf1, f);
  if (nmi_disable_core_updates) return;
  const struct { int to, from, size; } part[6] = {
    { 0x4100, dma_source_addr_0, 0x40 }, { 0x4120, dma_source_addr_1, 0x40 }, { 0x4140, dma_source_addr_2, 0x20 },
    { 0x4000, dma_source_addr_3, 0x40 }, { 0x4020, dma_source_addr_4, 0x40 }, { 0x4040, dma_source_addr_5, 0x20 },
  };
  for (int k = 0; k < 6; k++)
    if (part[k].from >= 0x8000 && part[k].from - 0x8000 + part[k].size <= kPixels)
      memcpy(&g_zenv.vram[part[k].to], f->pixels + part[k].from - 0x8000, part[k].size);
}

int *LinkFigures_Chosen(void) {
  Hd2dPrefs *p = &g_hd2d_prefs;
  if (!g_zenv.sram) return &p->figure;
  const int at = g_ram[0xc8];  // selectfile_R16
  if (main_module_index == 1) return at < 3 && WORD(g_zenv.sram[at * 0x500 + 0x3e5]) == 0x55aa ? &p->figure_of[at] : &p->figure;
  if (main_module_index < 5 || main_module_index == 20) return &p->figure;  // the title, a new name, the story
  return srm_var1 == 2 || srm_var1 == 4 || srm_var1 == 6 ? &p->figure_of[srm_var1 / 2 - 1] : &p->figure;
}
void LinkFigures_Again(void) { LinkFigures_Use(LinkFigures_Find(*LinkFigures_Chosen())); }

// The first file has his usual tiles. The others take those of the sword and of what he holds: here nobody
// uses them, and in the game they are filled anew in every frame.
static const uint8 kFileTiles[3] = { 0x00, 0x06, 0x20 };
int LinkFigures_FileTile(int file) { return kFileTiles[file]; }

void LinkFigures_Frame(void) {
  if (!g_count || !g_zenv.ppu) return;
  const int now = LinkFigures_Find(*LinkFigures_Chosen());
  if (now != g_now) LinkFigures_Use(now);
  if (main_module_index != 1 || nmi_disable_core_updates) return;
  for (int k = 0; k < 3; k++) {
    const Figure *f = g_figures[LinkFigures_Find(g_hd2d_prefs.figure_of[k])];
    RecolourAll(0x81 + k * 0x20, f);
    const int from[4] = { dma_source_addr_3, dma_source_addr_4, dma_source_addr_0, dma_source_addr_1 };  // head and body, the upper halves first
    for (int i = 0; i < 4; i++)
      if (from[i] >= 0x8000 && from[i] - 0x8000 + 0x40 <= kPixels)
        memcpy(&g_zenv.vram[0x4000 + (kFileTiles[k] + (i & 1) * 2 + (i >> 1) * 16) * 16], f->pixels + from[i] - 0x8000, 0x40);
  }
}

void LinkFigures_NewFile(int file) { if (file >= 0 && file < 3) g_hd2d_prefs.figure_of[file] = g_hd2d_prefs.figure, Hd2dSettings_Save(); }
void LinkFigures_CopyFile(int to, int from) {
  if (to >= 0 && to < 3 && from >= 0 && from < 3) g_hd2d_prefs.figure_of[to] = g_hd2d_prefs.figure_of[from], Hd2dSettings_Save();
}
