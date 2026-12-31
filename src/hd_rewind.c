// The rewind, as in the emulators: while the key is held the game goes back
// one frame per frame shown (real time backwards, as RetroArch with a
// granularity of 1), as far as the last minute (the rewind of the SNES Classic
// and of Nintendo Switch Online); released, the game goes on from there.
// Every game frame the state is saved and only the bytes changed since the
// frame before are kept, with their old values: the newest record turns the
// current state back into the one before it.
//
// Only the state of the SNES goes back (SaveSnesState, the same as a quick
// save): the pictures of the HD-2D renderer are thrown away and grow back from
// the loaded state (Hd2dFar_Forget, Seamless_Forget, LinkFigures_Again), as
// when a saved state is loaded. The ghost fork keeps more there (the HD state
// of each effect, the sound backwards); none of that exists here.
#include <stdlib.h>
#include <string.h>
#include "hd_rewind.h"
#include "zelda_rtl.h"
#include "variables.h"
#include "util.h"
#include "audio.h"
#include "hd2d/scene.h"
#include "hd2d/seamless.h"
#include "hd2d/figures.h"

enum {
  kRewindFrames = 60 * 60,          // one minute
  kRewindMaxBytes = 256 << 20,      // memory limit, the oldest frames go first
};

typedef struct RewindRec {
  uint8 *data;
  uint32 size;
  // The size of the frame changes when live copies of the areas around come
  // or go (at its end): the patch covers the bytes both frames have, then
  // the rest of the older frame follows as it is
  uint32 prev_size, patch_size;
  // the key log at that frame (the replays stay right after a rewind)
  uint32 log_size, total_frames, frames_since_last;
  uint16 last_inputs;
} RewindRec;

static RewindRec g_rw[kRewindFrames];
static int g_rw_head, g_rw_count;   // g_rw_head = next record written
static size_t g_rw_bytes;
static ByteArray g_rw_cur, g_rw_new, g_rw_patch;
static RewindRec g_rw_cur_log;      // key log fields of g_rw_cur
static bool g_rw_have_cur, g_rw_loaded;

static void Rewind_Drop(int i) {
  free(g_rw[i].data);
  g_rw_bytes -= g_rw[i].size;
  g_rw[i].data = NULL, g_rw[i].size = 0;
}

void Rewind_Clear(void) {
  while (g_rw_count) {
    g_rw_head = (g_rw_head + kRewindFrames - 1) % kRewindFrames;
    Rewind_Drop(g_rw_head);
    g_rw_count--;
  }
  g_rw_head = 0;
  g_rw_have_cur = false;
}

static void Rewind_PutVl(ByteArray *a, uint32 v) {
  for (; v >= 0x80; v >>= 7)
    ByteArray_AppendByte(a, (uint8)(v | 0x80));
  ByteArray_AppendByte(a, (uint8)v);
}

static uint32 Rewind_GetVl(const uint8 **p) {
  uint32 v = 0;
  for (int sh = 0;; sh += 7) {
    uint8 b = *(*p)++;
    v |= (uint32)(b & 0x7f) << sh;
    if (!(b & 0x80))
      return v;
  }
}

// Records of (words to skip, words changed, their old values) that turn
// |now| back into |old|; the bytes after the last whole word always go in
static void Rewind_MakePatch(ByteArray *out, const uint8 *old, const uint8 *now, size_t size) {
  out->size = 0;
  size_t words = size / 4, i = 0, last = 0;
  const uint32 *o = (const uint32 *)old, *n = (const uint32 *)now;
  while (i < words) {
    // most of the state stays the same from one frame to the next: 16 words at
    // a time while they are all equal
    while (i + 16 <= words) {
      uint32 diff = 0;
      for (int k = 0; k < 16; k++)
        diff |= o[i + k] ^ n[i + k];
      if (diff)
        break;
      i += 16;
    }
    if (i >= words)
      break;
    if (o[i] == n[i]) {
      i++;
      continue;
    }
    size_t start = i;
    // a run ends after two equal words (one alone costs less than a new record)
    while (i < words && (o[i] != n[i] || (i + 1 < words && o[i + 1] != n[i + 1])))
      i++;
    Rewind_PutVl(out, (uint32)(start - last));
    Rewind_PutVl(out, (uint32)(i - start));
    ByteArray_AppendData(out, old + start * 4, (i - start) * 4);
    last = i;
  }
  ByteArray_AppendData(out, old + words * 4, size - words * 4);
}

static void Rewind_ApplyPatch(uint8 *state, size_t size, const uint8 *p, size_t psize) {
  size_t words = size / 4, w = 0, tail = size - words * 4;
  const uint8 *end = p + psize - tail;
  while (p < end) {
    w += Rewind_GetVl(&p);
    uint32 n = Rewind_GetVl(&p);
    memcpy(state + w * 4, p, n * 4);
    p += n * 4, w += n;
  }
  memcpy(state + words * 4, end, tail);
}

static void Rewind_KeyLog(RewindRec *r) {
  r->log_size = (uint32)state_recorder.log.size;
  r->total_frames = state_recorder.total_frames;
  r->frames_since_last = state_recorder.frames_since_last;
  r->last_inputs = state_recorder.last_inputs;
}

// After every game frame (only with a rewind key)
void Rewind_Record(void) {
  // not before the game starts, nor while a replay plays
  if (animated_tile_data_src == 0 || state_recorder.replay_mode) {
    Rewind_Clear();
    return;
  }
  g_rw_new.size = 0;
  SaveSnesState(&saveFunc, &g_rw_new);
  if (g_rw_have_cur) {
    size_t common = g_rw_cur.size < g_rw_new.size ? g_rw_cur.size : g_rw_new.size;
    Rewind_MakePatch(&g_rw_patch, g_rw_cur.data, g_rw_new.data, common);
    uint32 patch_size = (uint32)g_rw_patch.size;
    ByteArray_AppendData(&g_rw_patch, g_rw_cur.data + common, g_rw_cur.size - common);
    if (g_rw_count == kRewindFrames) {  // full: the oldest frame goes
      Rewind_Drop((g_rw_head + kRewindFrames - g_rw_count) % kRewindFrames);
      g_rw_count--;
    }
    RewindRec *r = &g_rw[g_rw_head];
    *r = g_rw_cur_log;
    r->size = (uint32)g_rw_patch.size;
    r->prev_size = (uint32)g_rw_cur.size, r->patch_size = patch_size;
    r->data = malloc(r->size ? r->size : 1);
    if (!r->data) {
      Rewind_Clear();
      return;
    }
    memcpy(r->data, g_rw_patch.data, r->size);
    g_rw_bytes += r->size;
    g_rw_head = (g_rw_head + 1) % kRewindFrames;
    g_rw_count++;
    while (g_rw_bytes > kRewindMaxBytes && g_rw_count > 1) {
      Rewind_Drop((g_rw_head + kRewindFrames - g_rw_count) % kRewindFrames);
      g_rw_count--;
    }
  }
  ByteArray t = g_rw_cur;
  g_rw_cur = g_rw_new, g_rw_new = t;
  Rewind_KeyLog(&g_rw_cur_log);
  g_rw_have_cur = true;
}

// One frame back; false when there is nothing older (the game stays there).
// The frame before is loaded and the game frame that led to the current one
// is played again with its keys: the first step leaves the game where it was
// (a resync, the HD-2D renderer grows back from the frame before) and each
// step after goes one frame back. The music stays off until the key is
// released (Rewind_End), as in the ghost fork.
bool Rewind_Step(void) {
  if (!g_rw_count || !g_rw_have_cur)
    return false;
  uint16 inputs = g_rw_cur_log.last_inputs;  // pressed in the current frame
  int i = (g_rw_head + kRewindFrames - 1) % kRewindFrames;
  RewindRec *r = &g_rw[i];
  size_t common = g_rw_cur.size < r->prev_size ? g_rw_cur.size : r->prev_size;
  Rewind_ApplyPatch(g_rw_cur.data, common, r->data, r->patch_size);
  ByteArray_Resize(&g_rw_cur, r->prev_size);
  memcpy(g_rw_cur.data + common, r->data + r->patch_size, r->prev_size - common);
  g_rw_cur_log = *r;
  g_rw_cur_log.data = NULL, g_rw_cur_log.size = 0;
  Rewind_Drop(i);
  g_rw_head = i;
  g_rw_count--;

  // the key log goes back with the game
  if (state_recorder.log.size >= g_rw_cur_log.log_size)
    state_recorder.log.size = g_rw_cur_log.log_size;
  state_recorder.total_frames = g_rw_cur_log.total_frames;
  state_recorder.frames_since_last = g_rw_cur_log.frames_since_last;
  state_recorder.last_inputs = g_rw_cur_log.last_inputs;

  // as a quick save is loaded; the picture of the HD-2D renderer starts again
  // from it, and the music once released (Rewind_End), the sound is off
  // meanwhile
  ZeldaApuLock();
  LoadFuncState st = { g_rw_cur.data, g_rw_cur.data + g_rw_cur.size };
  InternalSaveLoad(&loadFunc, &st);
  memcpy(g_zenv.ram + 0x1DBA0, g_zenv.ram + 0x1b00, 224 * 2); // hdma table was moved
  ZeldaApuUnlock();
  EmuSynchronizeWholeState();
  Hd2dFar_Forget();
  Seamless_Forget();
  LinkFigures_Again();
  g_rw_loaded = true;
  ZeldaRunFrame(inputs);
  return true;
}

// Key released: the music goes on from the frame reached
void Rewind_End(void) {
  if (!g_rw_loaded)
    return;
  g_rw_loaded = false;
  ZeldaApuLock();
  ZeldaRestoreMusicAfterLoad_Locked(false);
  ZeldaApuUnlock();
}