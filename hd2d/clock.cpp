// The time of day outside: half an hour of day, half an hour of night. The sun and the moon go from east to west.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include "hd2d/clock.h"
#include "hd2d/settings.h"

namespace hd2d {
namespace {
const char kFile[] = "saves/hd2d_time.txt";
const float kSecondsPerHour = 3600.0f / 24;  // the whole day takes an hour
int g_mode = 1;
bool g_read, g_held;
float g_hour = 10, g_since;
float g_year;       // 0 to 4: spring, summer, autumn, winter
Season g_season;
bool g_season_on;

struct Key { float hour, r, g, b, colour; };  // what the light does to every colour, and how much of it is left
const Key kKeys[] = {
  { 0, 0.60f, 0.71f, 0.95f, 0.82f }, { 4.6f, 0.60f, 0.71f, 0.95f, 0.82f }, { 6, 0.88f, 0.74f, 0.80f, 0.95f }, { 7.5f, 1.05f, 0.95f, 0.87f, 1 }, { 9, 1, 1, 1, 1 },
  { 15.5f, 1, 1, 1, 1 }, { 17, 1.10f, 0.92f, 0.74f, 1 }, { 18, 0.98f, 0.70f, 0.62f, 1 }, { 19.4f, 0.68f, 0.69f, 0.88f, 0.88f }, { 20.6f, 0.60f, 0.71f, 0.95f, 0.82f }, { 24, 0.60f, 0.71f, 0.95f, 0.82f },
};
float Smooth(float a, float b, float x) { const float t = std::min(std::max((x - a) / (b - a), 0.0f), 1.0f); return t * t * (3 - 2 * t); }

void Read() {
  g_read = true;
  if (FILE *f = fopen(kFile, "r")) {
    float h, year = 0;
    int on = 1;
    const int got = fscanf(f, "%f %d %f", &h, &on, &year);
    if (got == 3 && year >= 0 && year < 4) g_year = year;
    if (got >= 1 && h >= 0 && h < 24) g_hour = h, g_mode = std::min(std::max(on, 0), 2);
    fclose(f);
  }
}
void Write() {
  if (getenv("TIME") || getenv("HD2D_DEV")) return;
  if (FILE *f = fopen(kFile, "w")) fprintf(f, "%.3f %d %.4f\n", g_hour, g_mode, g_year), fclose(f);
}
float RealHour() {
  const time_t now = time(nullptr);
  const tm *t = localtime(&now);
  return t ? std::min(t->tm_hour + t->tm_min / 60.0f + t->tm_sec / 3600.0f, 23.999f) : 12;
}
}  // namespace

int ClockMode() { if (!g_read) Read(); return getenv("HD2D_DEV") ? getenv("REALDAY") ? 2 : 1 : g_mode; }
bool ClockOn() { return ClockMode() != 0; }
void ClockSet(int mode) { ClockOn(), g_mode = mode, Write(); }
void ClockSkip(float hours) { if (ClockMode() != 2) g_hour = std::fmod(g_hour + hours + 24, 24.0f), Write(); }
float ClockHour() { return ClockMode() == 2 ? RealHour() : g_hour; }
extern "C" float Hd2d_Hour(void) { const char *fixed = getenv("TIME"); return fixed ? (float)atof(fixed) : ClockMode() == 2 ? RealHour() : ClockOn() && !getenv("HD2D_DEV") ? g_hour : 12; }

const int kYearMinutes[8] = { 4, 10, 20, 40, 60, 120, 240, 480 };
static int SeasonChoice() {
  if (getenv("SEASON")) return atoi(getenv("SEASON"));
  return getenv("HD2D_DEV") && !getenv("KEEPSETTINGS") ? kSeason_None : g_hd2d_prefs.season;
}
Season SeasonRun(float dt) {
  if (!g_read) Read();
  const int choice = SeasonChoice();
  float to[4] = {}, year = -1;
  if (choice >= kSeason_Spring && choice <= kSeason_Winter) to[choice - 1] = 1;
  else if (choice == kSeason_Turns) year = g_year = std::fmod(g_year + std::min(dt, 0.1f) * 4 / (60.0f * kYearMinutes[g_hd2d_prefs.year]), 4.0f);
  else if (choice == kSeason_Date) {
    const time_t now = time(nullptr);
    const tm *t = localtime(&now);
    year = t ? std::fmod((t->tm_yday - 59 + 365) % 365 * 4 / 365.0f, 4.0f) : 1;  // spring begins with March
  }
  if (year >= 0) {  // near its end the next one comes little by little
    const int k = std::min((int)year, 3);
    const float next = Smooth(0.78f, 1, year - k);
    to[k] = 1 - next, to[(k + 1) & 3] = next;
  }
  float *const now[4] = { &g_season.spring, &g_season.summer, &g_season.autumn, &g_season.winter };
  const float step = g_season_on && !getenv("SEASON") ? std::min(dt, 0.1f) / 0.9f : 1;  // when somebody chooses another one it does not jump
  g_season_on = true;
  for (int k = 0; k < 4; k++) *now[k] += std::min(std::max(to[k] - *now[k], -step), step);
  return g_season;
}
int SeasonNow() {
  if (SeasonChoice() == kSeason_None) return -1;
  const float w[4] = { g_season.spring, g_season.summer, g_season.autumn, g_season.winter };
  return (int)(std::max_element(w, w + 4) - w);
}

DayLight ClockRun(float dt, bool story_night) {
  if (!g_read) Read();
  if (story_night) g_held = true;
  else {
    if (g_held) g_hour = 6.2f, g_held = false;  // the night in which it all began is over
    g_hour = std::fmod(g_hour + std::min(dt, 0.1f) / kSecondsPerHour, 24.0f);
    if ((g_since += std::min(dt, 0.1f)) > 20) g_since = 0, Write();
  }
  const char *fixed = getenv("TIME");
  const bool dev = getenv("HD2D_DEV") != nullptr;
  DayLight d{ { 1, 1, 1 }, 1, { -0.62f, 1.0f, 0.38f }, 1, 0, 0 };
  const int mode = ClockMode();
  if (!mode || story_night || (dev && !fixed && mode != 2)) return d;
  const float hour = fixed ? (float)atof(fixed) : mode == 2 ? RealHour() : g_hour;
  int k = 0;
  while (hour >= kKeys[k + 1].hour && kKeys[k + 1].hour < 24) k++;
  const Key &a = kKeys[k], &b = kKeys[k + 1];
  const float t = (hour - a.hour) / (b.hour - a.hour);
  d.tint[0] = a.r + (b.r - a.r) * t, d.tint[1] = a.g + (b.g - a.g) * t, d.tint[2] = a.b + (b.b - a.b) * t, d.colour = a.colour + (b.colour - a.colour) * t;
  // Up in the east, down in the west, and never so low that the shadows have no end. In small steps, so that they do not crawl all the time.
  const bool sun = hour >= 6 && hour < 18;
  const float way = sun ? (hour - 6) / 12 : std::fmod(hour + 6, 24.0f) / 12, step = std::floor(way * 360) / 360, angle = step * 3.14159265f;
  d.from[0] = std::cos(angle) * 1.12f, d.from[1] = 0.55f + 0.75f * std::sin(angle), d.from[2] = 0.38f;
  d.shadow = Smooth(0, 0.05f, way) * (1 - Smooth(0.95f, 1, way)) * (sun ? 1.0f : 0.80f);  // between sun and moon there are none
  d.evening = std::max(Smooth(17.2f, 18.8f, hour), 1 - Smooth(5.2f, 6.6f, hour));
  const float night = std::max(Smooth(19.0f, 20.6f, hour), 1 - Smooth(4.6f, 6.0f, hour));
  d.sparkle = std::max(Smooth(16.0f, 17.4f, hour), 1 - Smooth(6.6f, 8.0f, hour)) * (1 - 0.6f * night);
  return d;
}
}  // namespace hd2d
