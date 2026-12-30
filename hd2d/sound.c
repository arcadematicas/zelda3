#include <math.h>
#include <string.h>
#include "hd2d/hd2d.h"
#include "hd2d/settings.h"
#include "hd2d/sound.h"
#include "hd2d/weather.h"
#include "src/variables.h"

typedef struct Place { float echo, size, wind, birds, crickets, water, deep, rain, dull; } Place;  // dull: the rain is heard through a roof
static Place g_to, g_now;
static float g_clap_loud, g_clap_far;
static volatile int g_claps;

void Hd2dSound_Frame(void) {
  const int m = main_module_index;
  static const Place kNone;
  if (!((m >= 7 && m <= 19) || m == 21 || m == 24)) { g_to = kNone; return; }
  const Hd2dWeatherSound sky = Hd2dWeather_Sound();
  if (m == 8 || m == 10 || m == 17 || m == 15 || m == 16) return;  // on the way, the next place is not there yet
  Place p = kNone;
  bool roof = false, rock = false;
  if (player_is_indoors) {
    const bool palace = BYTE(cur_palace_index_x2) < 28;
    // Houses have a wooden floor and are small, everything else is of stone.
    const bool house = !palace && (main_tile_theme_index == 3 || main_tile_theme_index == 15 || main_tile_theme_index == 17);
    roof = house, rock = !house;
    p.echo = palace ? 0.42f : house ? 0.0f : 0.50f, p.size = palace ? 0.84f : 0.80f;
    p.deep = palace ? 0.35f : 0;
  } else if (BYTE(overworld_screen_index) < 0x82) {
    const int area = BYTE(overworld_screen_index) & 0x3f;
    const bool dark = (BYTE(overworld_screen_index) & 0x40) != 0, far_off = BYTE(overworld_screen_index) >= 0x80;
    const float hour = Hd2d_Hour();
    const bool night = hour < 5.6f || hour > 19.6f, rain = sram_progress_indicator < 2 || (dark && area == 0x30);
    const int col = area & 7, row = area >> 3;
    const bool peak = row <= 1 && col >= 3, desert = row >= 6 && col <= 1;
    const bool falls = BYTE(overworld_screen_index) == 0x81 || area == 0x0f, lake = !far_off && ((row >= 6 && col >= 4 && col <= 6) || area == 0x37);
    const bool woods = !far_off && ((row <= 1 && col <= 2) || area == 0x10 || area == 0x1a || area == 0x2a || area == 0x32 || area == 0x33);
    if (peak) p.wind = area == 7 || area == 3 || area == 5 ? 1.0f : 0.8f, p.echo = 0.12f, p.size = 0.72f;
    else if (desert && !rain) p.wind = 0.6f;
    else if (dark) p.wind = 0.32f, p.deep = 0.25f;
    else p.wind = 0.10f;
    if (falls) p.water = 1.0f;
    else if (lake) p.water = 0.22f;
    if (!dark && !peak && !desert && !rain) {
      if (night) p.crickets = woods ? 1.0f : 0.7f;
      else p.birds = woods ? 1.0f : far_off ? 0.4f : 0.45f;
    }
    // In winter no crickets chirp, and only few birds sing.
    const float warm = 1 - Hd2d_Winter();
    p.crickets *= warm, p.birds *= 0.25f + 0.75f * warm;
    if (BYTE(overworld_screen_index) == 0 && !(save_ow_event_info[0x80] & 0x40)) p.birds = p.crickets = 0, p.wind = 0.3f;  // the fog swallows everything
  }
  if (!g_hd2d_prefs.place_sound) p = kNone;
  if (sky.rain > 0.01f && !rock) {
    p.rain = roof ? 0.45f * sky.rain : sky.rain, p.dull = roof, p.birds = p.crickets = 0;
  }
  if (!roof && !rock && p.wind < 0.9f * sky.wind) p.wind = 0.9f * sky.wind;
  static int claps;
  if (claps != sky.claps) {
    claps = sky.claps;
    if (!rock) g_clap_loud = sky.clap * (roof ? 0.5f : 1.0f), g_clap_far = roof ? 1 : sky.far_off, g_claps++;
  }
  g_to = p;
}

static uint32 g_seed = 12345;
static float Random(void) { g_seed = g_seed * 1664525 + 1013904223; return (float)(g_seed >> 8) * (1.0f / 16777216); }

// Schroeder: four echoes that ring and two that blur, for each side.
enum { kLongest = 2600 };
static const int kRing[2][4] = { { 1557, 1617, 1491, 1422 }, { 1580, 1640, 1514, 1445 } }, kBlur[2][2] = { { 225, 556 }, { 248, 579 } };
static float g_ring[2][4][kLongest], g_soft[2][4], g_blur[2][2][1000];
static int g_ring_at[2][4], g_blur_at[2][2];

static float Echo(int side, float in, float back, float scale) {
  float sum = 0;
  for (int k = 0; k < 4; k++) {
    const int n = (int)(kRing[side][k] * scale);
    int *at = &g_ring_at[side][k];
    if (*at >= n) *at = 0;
    const float old = g_ring[side][k][*at];
    g_soft[side][k] += (old - g_soft[side][k]) * 0.55f;  // stone takes away the high tones first
    g_ring[side][k][(*at)++] = in + g_soft[side][k] * back + 1e-15f;
    sum += old;
  }
  for (int k = 0; k < 2; k++) {
    const int n = (int)(kBlur[side][k] * scale);
    int *at = &g_blur_at[side][k];
    if (*at >= n) *at = 0;
    const float old = g_blur[side][k][*at], v = sum + old * 0.5f;
    g_blur[side][k][(*at)++] = v;
    sum = old - v * 0.5f;
  }
  return sum;
}

// One bird at a time, and long breaks.
static struct { float wait, t, length, from, to, phase, left, gap, trill; int notes; } g_bird = { 3 };

static float Bird(float dt, float amount) {
  if (g_bird.wait > 0) {
    if (amount > 0.05f) g_bird.wait -= dt * amount;
    if (g_bird.wait > 0) return 0;
    g_bird.notes = 2 + (int)(Random() * 4), g_bird.left = 0.25f + 0.5f * Random(), g_bird.from = 2500 + 1500 * Random(), g_bird.to = g_bird.from * (0.78f + 0.5f * Random());
    g_bird.length = 0.06f + 0.09f * Random(), g_bird.gap = 0.04f + 0.10f * Random(), g_bird.trill = Random() < 0.4f ? 28 : 0, g_bird.t = 0;
  }
  g_bird.t += dt;
  if (g_bird.t >= g_bird.length + g_bird.gap) {
    g_bird.t = 0;
    if (--g_bird.notes <= 0) { g_bird.wait = 5 + 9 * Random(); return 0; }
    g_bird.to *= 0.94f + 0.12f * Random();
  }
  if (g_bird.t >= g_bird.length) return 0;
  const float x = g_bird.t / g_bird.length, tone = g_bird.from + (g_bird.to - g_bird.from) * x + (g_bird.trill ? 260 * sinf(g_bird.t * g_bird.trill * 6.2832f) : 0);
  g_bird.phase += tone * dt;
  g_bird.phase -= floorf(g_bird.phase);
  return sinf(g_bird.phase * 6.2832f) * sinf(x * 3.14159f);
}

void Hd2dSound_Mix(int16 *out, int samples, int freq, const int16 *effects) {
  static float wind[2][3], water[2][2], deep_phase, cricket_phase, gust, gust_to, gust_wait, second, echo_left, hiss[2][3], roll[2][3], tick[2], clap_t = 99, clap_loud, clap_far, rumble, rumble_to;
  static int claps;
  const float dt = 1.0f / freq, step = 1.0f - expf(-dt / 0.9f);
  float *now = (float *)&g_now;
  const float *to = (const float *)&g_to;
  bool any = false;
  for (int k = 0; k < (int)(sizeof(Place) / sizeof(float)); k++) any |= now[k] > 0.001f || to[k] > 0;
  if (claps != g_claps) claps = g_claps, clap_t = 0, clap_loud = g_clap_loud, clap_far = g_clap_far, rumble = 0, rumble_to = 1;
  if (!any && echo_left <= 0 && clap_t > 8) return;
  if (g_to.echo > 0) echo_left = 3; else echo_left -= samples * dt;  // it rings on for a moment
  if (g_to.size > 0) g_now.size = g_to.size;
  const float scale = freq / 44100.0f * 1.35f;
  for (int i = 0; i < samples; i++) {
    for (int k = 0; k < (int)(sizeof(Place) / sizeof(float)); k++) if (k != 1) now[k] += (to[k] - now[k]) * step;
    second += dt;
    if (second >= 1000) second = 0;
    if ((gust_wait -= dt) < 0) gust_wait = 1.5f + 3 * Random(), gust_to = 0.25f + 0.75f * Random();
    gust += (gust_to - gust) * dt * 0.8f;
    const float bird = Bird(dt, g_now.birds) * (g_now.birds > 0.05f ? 0.4f + 0.6f * g_now.birds : 0) * 480;
    const float beat = second * 1.35f - floorf(second * 1.35f), pulse = beat < 0.24f ? sinf(beat / 0.08f * 3.14159f) : 0;  // three short ones, then a break
    cricket_phase += 4150 * dt, cricket_phase -= floorf(cricket_phase);
    const float cricket = g_now.crickets * 150 * pulse * pulse * sinf(cricket_phase * 6.2832f);
    deep_phase += 46 * dt, deep_phase -= floorf(deep_phase);
    const float deep = g_now.deep * 330 * sinf(deep_phase * 6.2832f) * (0.6f + 0.4f * sinf(second * 0.7f));
    float thunder = 0;
    if (clap_t < 8) {  // it rolls: swells and falls while it dies away
      clap_t += dt;
      if (Random() < dt * 7) rumble_to = 0.25f + 0.75f * Random();
      rumble += (rumble_to - rumble) * dt * 9;
      const float rise = clap_t / (0.05f + 0.35f * clap_far);
      thunder = clap_loud * rumble * (rise < 1 ? rise : 1) * expf(-clap_t * (0.75f + 0.25f * clap_far));
    }
    const int from = i * 534 / samples;
    for (int side = 0; side < 2; side++) {
      const float noise = Random() * 2 - 1, open = 0.012f + 0.050f * gust + (side ? 0.004f : 0);
      float *w = wind[side], *q = water[side];
      w[0] += (noise - w[0]) * open, w[1] += (w[0] - w[1]) * open, w[2] += (w[1] - w[2]) * 0.0025f;
      q[0] += (noise - q[0]) * 0.22f, q[1] += (q[0] - q[1]) * 0.03f;
      float v = (w[1] - w[2]) * g_now.wind * (0.35f + 0.65f * gust) * 7200 + (q[0] - q[1]) * g_now.water * 1500 * (0.85f + 0.15f * sinf(second * (side ? 1.3f : 1.1f)));
      if (g_now.rain > 0.001f) {  // a hiss, and single drops close by
        float *h = hiss[side];
        const float n = Random() * 2 - 1, high = 0.50f - 0.40f * g_now.dull;
        h[0] += (n - h[0]) * high, h[1] += (h[0] - h[1]) * 0.05f;
        if (Random() < dt * 260 * g_now.rain) tick[side] = 0.4f + 0.6f * Random();
        tick[side] -= tick[side] * dt * 900;
        v += g_now.rain * ((h[0] - h[1]) * (900 + 1400 * g_now.dull) + n * tick[side] * 700 * (1 - 0.8f * g_now.dull));
      }
      if (thunder > 0.0005f) {
        float *r = roll[side];
        const float n = Random() * 2 - 1, open_ = 0.010f + 0.030f * (1 - clap_far) * expf(-clap_t * 3);  // sharp at first when it is close
        r[0] += (n - r[0]) * open_, r[1] += (r[0] - r[1]) * open_, r[2] += (r[1] - r[2]) * 0.0015f;
        v += (r[1] - r[2]) * thunder * 90000;
      }
      v += bird * (side ? g_bird.left : 1 - g_bird.left) * 1.4f + cricket * (side ? 0.75f : 1.0f) + deep;
      const float ring = g_now.echo > 0.001f || echo_left > 0 ? Echo(side, effects[from * 2 + side], g_now.size, scale) * g_now.echo * 0.16f : 0;
      const float sum = out[i * 2 + side] + v + ring;
      out[i * 2 + side] = (int16)(sum < -32768 ? -32768 : sum > 32767 ? 32767 : sum);
    }
  }
}
