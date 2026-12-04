// Sounds of our own, made here note by note (no samples), mixed over the
// game's sound (ZeldaRenderAudio) or alone while the Esc menu holds the game
// (AudioCallback):
// - achievement: short and soft (0.7 seconds), a D major chord that rises in
//   a quick cascade (D4 and F#5 together, then A5, then D6) over a gentle
//   swell, with a faint high sparkle;
// - Esc menu opening and closing: two soft, almost pure "bubbles", rising
//   (G5 to E6) when it opens and falling (E6 to B5) when it closes.
//   Closing, the game's sound starts again: it stays silent under the
//   first bubble and comes back as the second one fades.
#include "hd_chime.h"
#include <math.h>
#include <string.h>

#define kTwoPi 6.283185307179586

typedef struct ChimeNote {
  float start;   // seconds from the beginning of the sound
  float freq;    // Hz
  float amp;     // peak level (1 = full scale)
  float decay;   // seconds for the level to fall to 1/e
} ChimeNote;

// Partial: ratio to the note, level, how much faster it fades
typedef float ChimePartial[3];

typedef struct ChimeSound {
  const ChimeNote *notes;
  int note_count;
  const ChimePartial *partials;
  int partial_count;
  float length;  // seconds
  float attack;  // the swell of each note, seconds
  float fade;    // fade out at the very end, seconds
  float duck;    // > 0: the game's sound is silent until then and comes
                 // back by the end (the menu closing: the game starts
                 // again under it), seconds
} ChimeSound;

static const ChimeNote kAchNotes[] = {
  { 0.000f, 293.66f, 0.18f, 0.26f },   // D4, the warm base
  { 0.000f, 739.99f, 0.24f, 0.22f },   // F#5
  { 0.070f, 880.00f, 0.27f, 0.22f },   // A5
  { 0.140f, 1174.66f, 0.24f, 0.24f },  // D6
  { 0.165f, 3520.00f, 0.032f, 0.10f }, // A7, the sparkle
};

static const ChimeNote kOpenNotes[] = {
  { 0.000f, 783.99f, 0.13f, 0.075f },  // G5
  { 0.080f, 1318.51f, 0.12f, 0.090f }, // E6
};

static const ChimeNote kCloseNotes[] = {
  { 0.000f, 1318.51f, 0.10f, 0.065f }, // E6
  { 0.070f, 987.77f, 0.11f, 0.085f },  // B5
};

// Bell: a little off at the top, the glassy touch
static const ChimePartial kBell[] = {
  { 1.0f, 1.00f, 1.0f },
  { 2.0f, 0.28f, 1.8f },
  { 3.01f, 0.10f, 2.6f },
  { 4.17f, 0.06f, 3.5f },
};

// Bubble: almost a pure tone
static const ChimePartial kBubble[] = {
  { 1.0f, 1.00f, 1.0f },
  { 2.0f, 0.08f, 2.0f },
};

#define COUNT(a) (int)(sizeof(a) / sizeof((a)[0]))
static const ChimeSound kSounds[kChime_Count] = {
  { kAchNotes, COUNT(kAchNotes), kBell, COUNT(kBell), 0.70f, 0.040f, 0.10f, 0 },
  { kOpenNotes, COUNT(kOpenNotes), kBubble, COUNT(kBubble), 0.42f, 0.012f, 0.08f, 0 },
  { kCloseNotes, COUNT(kCloseNotes), kBubble, COUNT(kBubble), 0.38f, 0.012f, 0.08f, 0.16f },
};

// One voice per sound, so they do not cut each other
static volatile int g_requests[kChime_Count];  // HdChime_Play calls (game thread)
static int g_taken[kChime_Count];              // requests seen by the mixer (audio thread)
static double g_pos[kChime_Count] = { -1, -1, -1 };  // seconds into the sound, -1 = none

void HdChime_Play(int which) {
  if (which >= 0 && which < kChime_Count)
    g_requests[which]++;
}

// Level of sound s at time t (seconds), -1..1
static float ChimeAt(const ChimeSound *s, double t) {
  float v = 0;
  for (int i = 0; i < s->note_count; i++) {
    const ChimeNote *n = &s->notes[i];
    double u = t - n->start;
    if (u < 0)
      continue;
    // a soft swell instead of a strike
    float att = u < s->attack ? (float)(u / s->attack) : 1.0f;
    for (int k = 0; k < s->partial_count; k++) {
      float env = att * expf(-(float)u * s->partials[k][2] / n->decay);
      if (env < 1e-4f)
        continue;
      v += n->amp * s->partials[k][1] * env * (float)sin(kTwoPi * n->freq * s->partials[k][0] * u);
    }
  }
  if (t > s->length - s->fade)
    v *= (float)((s->length - t) / s->fade);
  return v;
}

// Adds the sounds playing to the audio buffer (samples frames of channels at
// freq Hz)
void HdChime_Mix(int16 *buf, int samples, int channels, int freq) {
  if (freq <= 0)
    return;
  double dt = 1.0 / freq;
  for (int w = 0; w < kChime_Count; w++) {
    int req = g_requests[w];
    if (req != g_taken[w])
      g_taken[w] = req, g_pos[w] = 0;
    const ChimeSound *s = &kSounds[w];
    for (int i = 0; i < samples && g_pos[w] >= 0; i++) {
      if (g_pos[w] >= s->length) {
        g_pos[w] = -1;
        break;
      }
      double t = g_pos[w];
      int x = (int)(ChimeAt(s, t) * 32767.0f);
      g_pos[w] += dt;
      // the game's sound under it: silent, then back smoothly
      float g = s->duck <= 0 || t >= s->length ? 1.0f :
                t < s->duck ? 0.0f : (float)((t - s->duck) / (s->length - s->duck));
      for (int c = 0; c < channels; c++) {
        int v = (int)(buf[i * channels + c] * g * g) + x;
        buf[i * channels + c] = (int16)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
      }
    }
  }
}
