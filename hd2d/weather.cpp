// The weather of the light world. Clouds come up, it rains for a few minutes, sometimes with lightning and thunder, then
// it clears up and the puddles dry. Spring has light rain, summer more of it, autumn wind and leaves. In winter it snows.
// The dark world has no rain of its own, but at times a storm chases its withered leaves.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include "hd2d/clock.h"
#include "hd2d/hd2d.h"
#include "hd2d/settings.h"
#include "hd2d/weather.h"

namespace hd2d {
namespace {
Weather g_now;
bool g_rains, g_storm;
float g_wait = -1;           // seconds until the next shower, or to the end of this one
int g_often = -1;            // the setting the time was chosen for
float g_power, g_wind;       // of this shower
float g_blow, g_blow_wait = 40;  // autumn, and the dark world: at times it is windy without any rain, how strong, and until it changes
float g_breath;              // it gets stronger and weaker while it lasts
float g_place;               // 0 where it never rains
float g_open;                // 0 where there is no wind either
bool g_dark;
float g_winter;
float g_next = 6, g_beat = 99, g_size;                 // lightning: the next one, since the last one, how bright it is
float g_clap_in = -1, g_clap, g_far; int g_claps;      // thunder comes after it
bool g_inside;

float Random() { return (float)rand() / (float)RAND_MAX; }
float Toward(float now, float to, float step) { return now + std::min(std::max(to - now, -step), step); }

float Pause(int often) { return (often <= 1 ? 840.0f : often == 2 ? 420.0f : 180.0f) * (0.5f + Random()); }

void Begin(const Season &s) {
  const Hd2dPrefs &p = g_hd2d_prefs;
  const float r = Random();
  g_rains = true, g_wait = 90 + 150 * Random();
  const bool autumn = s.autumn >= 0.5f, spring = s.spring >= 0.5f;
  g_power = spring ? 0.25f + 0.25f * r : autumn ? 0.60f + 0.40f * r : 0.45f + 0.45f * r;
  if (p.rain) g_power = (p.rain == 1 ? 0.28f : p.rain == 2 ? 0.62f : 1.0f) * (0.92f + 0.16f * r);
  g_wind = autumn ? 0.6f + 0.4f * Random() : 0.25f * g_power;
  g_storm = Random() < (p.rain == 3 ? 0.75f : spring ? 0.20f : autumn ? 0.55f : 0.50f);
  g_next = 8 + 8 * Random();
}
void End() { g_rains = g_storm = false, g_wait = Pause(g_hd2d_prefs.weather_often); }

// Lights up twice, softly.
float Flash(float t) {
  auto beat = [&](float from, float size) { const float d = t - from; return d < 0 ? 0 : size * std::min(d / 0.07f, 1.0f) * std::exp(-std::max(d - 0.07f, 0.0f) * 5.0f); };
  return std::max(beat(0, 0.65f), beat(0.42f, 1.0f));
}
}  // namespace

Weather WeatherRun(float dt, WeatherPlace place, const Season &season) {
  const Hd2dPrefs &p = g_hd2d_prefs;
  dt = std::min(dt, 0.1f);
  g_inside = place == kWeather_Inside, g_winter = season.winter;
  if (const char *fixed = getenv("WEATHER")) {  // for checks: rain, dark, wind, flash, wet
    Weather w{};
    sscanf(fixed, "%f,%f,%f,%f,%f", &w.rain, &w.dark, &w.wind, &w.flash, &w.wet);
    return g_now = place == kWeather_Outside ? w : place == kWeather_Dark ? Weather{ 0, 0, w.wind, 0, 0 } : Weather{};
  }
  const bool dev = getenv("HD2D_DEV") && !getenv("WEATHERPLAY");
  if (place == kWeather_Away || dev || !p.weather || !Hd2d_Shows(kHd2dFx_Weather)) {
    g_rains = g_storm = false, g_wait = -1, g_clap_in = -1, g_beat = 99;
    return g_now = Weather{};
  }
  const bool always = p.weather_often >= 4;
  if (g_often != p.weather_often) {
    g_often = p.weather_often;
    if (!g_rains) g_wait = -1;
  }
  if (g_wait < 0) { if (g_rains && !always) End(); else if (always) Begin(season); else g_wait = Pause(g_often); }
  if (always && !g_rains) g_wait = std::min(g_wait, 3.0f);  // winter is over, or somebody ended it
  if (season.winter >= 0.5f) { if (g_rains) End(); g_wait = std::max(g_wait, always ? 0.0f : 20.0f); }
  else if ((g_wait -= dt) <= 0) { if (g_rains && !always) End(); else Begin(season); }

  // The clouds come first and go last.
  g_place = place == kWeather_Inside ? g_place : Toward(g_place, place != kWeather_Outside ? 0.0f : 1.0f, dt / 1.5f);
  g_open = place == kWeather_Inside ? g_open : Toward(g_open, place == kWeather_Never ? 0.0f : 1.0f, dt / 1.5f);
  if (place != kWeather_Inside) g_dark = place == kWeather_Dark;
  const float warm = 1 - std::min(season.winter * 2, 1.0f), wanted[] = { 0, 0.50f, 0.80f, 1.10f };
  static float rain, dark, wind, wet;
  g_breath += dt;
  const float breath = 1 + 0.12f * std::sin(g_breath * 0.21f) + 0.08f * std::sin(g_breath * 0.53f + 1);
  dark = Toward(dark, g_rains ? 0.35f + 0.45f * g_power + (g_storm ? 0.2f : 0) : 0, dt / 9);
  rain = Toward(rain, g_rains && dark > 0.25f ? g_power * breath : 0, dt / 11);
  if ((g_blow_wait -= dt) <= 0) {
    const float pause = p.weather_often <= 1 ? 300.0f : p.weather_often == 2 ? 170.0f : 80.0f;
    if (g_blow > 0) g_blow = 0, g_blow_wait = pause * (0.5f + Random());
    else g_blow = 0.40f + 0.50f * Random(), g_blow_wait = 40 + 70 * Random();
  }
  wind = Toward(wind, std::max(g_rains && !g_dark ? g_wind : 0, g_dark || season.autumn >= 0.5f ? g_blow : 0), dt / 7);
  wet = rain > 0.02f ? std::min(wet + dt * (0.25f + 0.75f * rain) / 18, std::max(wet, 0.62f + 0.38f * std::min(rain, 1.0f))) : std::max(wet - dt / 80, 0.0f);

  float flash = 0;
  if (g_storm && rain > 0.15f && (g_next -= dt) <= 0) {
    g_next = 6 + 14 * Random(), g_beat = 0, g_size = 0.45f + 0.55f * Random();
    g_far = 1 - g_size, g_clap = 0.45f + 0.55f * g_size, g_clap_in = 0.5f + 3.2f * g_far;
  }
  if (g_beat < 3) flash = Flash(g_beat += dt) * g_size;
  if (g_clap_in > 0 && (g_clap_in -= dt) <= 0 && p.thunder && g_place > 0.5f) g_claps++;

  const float here = g_place * warm;
  g_now.rain = rain * here;
  g_now.dark = std::min(dark * wanted[p.weather_dark & 3], 1.0f) * here;
  g_now.wind = p.weather_wind ? wind * g_open * (g_dark ? 1 : warm) : 0;
  g_now.flash = p.lightning ? flash * here : 0;
  g_now.wet = p.puddles ? wet * here : 0;
  return g_now;
}
bool WeatherRains() { return g_rains; }
bool WeatherWinter() { return g_winter >= 0.5f; }
void WeatherSwitch() {
  Season s{};
  const int now = SeasonNow();
  (now == 0 ? s.spring : now == 2 ? s.autumn : s.summer) = 1;
  if (g_rains) End(); else if (now != 3) Begin(s);
}
}  // namespace hd2d

extern "C" Hd2dWeatherSound Hd2dWeather_Sound(void) {
  using namespace hd2d;
  const bool on = g_hd2d_prefs.rain_sound;
  return { on ? g_now.rain : 0, on ? g_now.wind : 0, g_claps, g_clap, g_far };
}
