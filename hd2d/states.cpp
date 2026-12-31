#include "third_party/gl_core/gl_core_3_1.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <sys/stat.h>
#include <vector>
#include "hd2d/settings.h"
#include "hd2d/states.h"

namespace {
const int kWide = 480;  // of a stored picture
struct Picture {
  bool looked = false;
  int w = 0, h = 0;
  std::vector<unsigned char> rgb;  // from above
  GLuint tex = 0, fbo = 0;
  bool uploaded = false;
};
Picture g_pictures[kHd2dStates];
struct Place { int slot, x, y, w, h; };
std::vector<Place> g_places;
int g_capture = -1, g_asked = -1;
bool g_asked_save;

void Name(int slot, const char *kind, char *to, size_t size) { snprintf(to, size, "saves/save%d.%s", slot, kind); }

const Picture *Get(int slot) {
  Picture &p = g_pictures[slot];
  if (!p.looked) {
    p.looked = true, p.uploaded = false, p.w = p.h = 0;
    char name[64];
    Name(slot, "ppm", name, sizeof(name));
    if (FILE *f = fopen(name, "rb")) {
      int w = 0, h = 0;
      if (fscanf(f, "P6 %d %d 255", &w, &h) == 2 && fgetc(f) != EOF && w > 0 && w <= kWide && h > 0 && h <= kWide * 2) {
        p.rgb.resize((size_t)w * h * 3);
        if (fread(p.rgb.data(), 1, p.rgb.size(), f) == p.rgb.size()) p.w = w, p.h = h;
      }
      fclose(f);
    }
  }
  return p.w ? &p : nullptr;
}

// As large as fits into the place, in the shape it has.
void Fit(const Picture &p, const Place &at, float *x, float *y, float *w, float *h) {
  const float s = std::min((float)at.w / p.w, (float)at.h / p.h);
  *w = p.w * s, *h = p.h * s, *x = at.x + (at.w - *w) / 2, *y = at.y + (at.h - *h) / 2;
}

void Capture(int window_h, int px, int py, int pw, int ph) {
  const int slot = g_capture;
  g_capture = -1;
  if (pw < 16 || ph < 16) return;
  std::vector<unsigned char> all((size_t)pw * ph * 3);
  glBindFramebuffer(GL_READ_FRAMEBUFFER, 0), glPixelStorei(GL_PACK_ALIGNMENT, 1);
  glReadPixels(px, window_h - py - ph, pw, ph, GL_RGB, GL_UNSIGNED_BYTE, all.data());
  glPixelStorei(GL_PACK_ALIGNMENT, 4);
  const int w = std::min(pw, kWide), h = std::max((int)((long long)ph * w / pw), 1);
  std::vector<unsigned char> small((size_t)w * h * 3);
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++) {  // the mean of what each pixel covers
      const int x0 = x * pw / w, x1 = std::max((x + 1) * pw / w, x0 + 1), y0 = y * ph / h, y1 = std::max((y + 1) * ph / h, y0 + 1);
      unsigned sum[3] = {};
      for (int v = y0; v < y1; v++)
        for (int u = x0; u < x1; u++)
          for (int c = 0; c < 3; c++) sum[c] += all[((size_t)(ph - 1 - v) * pw + u) * 3 + c];
      for (int c = 0; c < 3; c++) small[((size_t)y * w + x) * 3 + c] = sum[c] / ((x1 - x0) * (y1 - y0));
    }
  char name[64];
  Name(slot, "ppm", name, sizeof(name));
  if (FILE *f = fopen(name, "wb")) {
    fprintf(f, "P6 %d %d 255\n", w, h);
    fwrite(small.data(), 1, small.size(), f);
    fclose(f);
  }
  if (slot < kHd2dStates) g_pictures[slot].looked = false;
}
}  // namespace

extern "C" void Hd2dStates_Saved(int slot) {
  char name[64];
  Name(slot, "ppm", name, sizeof(name));
  remove(name);  // without a new one rather none than that of another state
  g_capture = slot;
  if (slot < kHd2dStates) g_pictures[slot].looked = false;
}
extern "C" void Hd2dStates_Ask(bool save, int slot) { g_asked = slot, g_asked_save = save; }
extern "C" bool Hd2dStates_Take(bool *save, int *slot) {
  if (g_asked < 0) return false;
  *save = g_asked_save, *slot = g_asked, g_asked = -1;
  return true;
}
extern "C" bool Hd2dStates_Time(int slot, char *to, int size) {
  char name[64];
  Name(slot, "sav", name, sizeof(name));
  struct stat st;
  if (stat(name, &st)) return false;
  const time_t when = st.st_mtime;
  if (const tm *t = localtime(&when)) snprintf(to, size, "%02d.%02d. %02d:%02d", t->tm_mday, t->tm_mon + 1, t->tm_hour, t->tm_min);
  else snprintf(to, size, "?");
  return true;
}
extern "C" void Hd2dStates_NoPlaces(void) { g_places.clear(); }
extern "C" bool Hd2dStates_Place(int slot, unsigned *pixels, int width, int x, int y, int w, int h, int red_shift) {
  const Picture *p = Get(slot);
  if (!p) return false;
  const Place at{ slot, x, y, w, h };
  g_places.push_back(at);
  float fx, fy, fw, fh;
  Fit(*p, at, &fx, &fy, &fw, &fh);
  for (int v = 0; v < (int)fh; v++)
    for (int u = 0; u < (int)fw; u++) {
      const unsigned char *c = &p->rgb[((size_t)(v * p->h / (int)fh) * p->w + u * p->w / (int)fw) * 3];
      pixels[((int)fy + v) * width + (int)fx + u] = 0xff000000u | (unsigned)c[0] << red_shift | (unsigned)c[1] << 8 | (unsigned)c[2] << (16 - red_shift);
    }
  return true;
}
extern "C" void Hd2dStates_Frame(int window_h, int px, int py, int pw, int ph, float mx, float my, float sx, float sy) {
  if (g_capture >= 0) Capture(window_h, px, py, pw, ph);
  // The bent glass of the old television bends the menu as well, nothing straight may lie on it.
  if (!Hd2dSettings_Open() || g_places.empty() || g_hd2d_prefs.tube) return;
  glDisable(GL_SCISSOR_TEST);
  for (const Place &at : g_places) {
    Picture &p = g_pictures[at.slot];
    if (!p.looked || !p.w) continue;
    if (!p.tex) glGenTextures(1, &p.tex), glGenFramebuffers(1, &p.fbo);
    if (!p.uploaded) {
      glActiveTexture(GL_TEXTURE0), glBindTexture(GL_TEXTURE_2D, p.tex), glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
      glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, p.w, p.h, 0, GL_RGB, GL_UNSIGNED_BYTE, p.rgb.data());
      glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
      glBindFramebuffer(GL_READ_FRAMEBUFFER, p.fbo), glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, p.tex, 0);
      p.uploaded = true;
    }
    float x, y, w, h;
    Fit(p, at, &x, &y, &w, &h);
    // In the whole pixels of the menu, so that the frames around them stay.
    const int x0 = (int)(mx + (int)x * sx), y0 = (int)(my + (int)y * sy), x1 = (int)(mx + ((int)x + (int)w) * sx), y1 = (int)(my + ((int)y + (int)h) * sy);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, p.fbo), glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    glBlitFramebuffer(0, 0, p.w, p.h, x0, window_h - y0, x1, window_h - y1, GL_COLOR_BUFFER_BIT, GL_LINEAR);
  }
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
}
