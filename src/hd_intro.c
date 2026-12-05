// Intro FMV MSU1 per le partite nuove: riproduce alttp_msu1.msu (formato di
// msu1conv) e la pista 35 prima che cominci il gioco. Niente FFmpeg: i frame
// sono tile SNES 8bpp piu' una palette BGR555, decodificati qui; l'audio e'
// un PCM s16le stereo 44100 Hz caricato in memoria. Il tutto e' autonomo: se
// i file non ci sono, o se non si riesce ad aprire una finestra, non succede
// nulla e il gioco prosegue.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL.h>
#include "types.h"
#include "config.h"
#include "hd_intro.h"
#include "hd_menu.h"

enum {
  kIntroWidth = 224,
  kIntroHeight = 144,
  kIntroFps = 30,
  kFrameBytes = 33024,   // 32512 tile + 512 palette
  kTileBytes = 32512,
  kPalBytes = 512,
};

static bool g_intro_pending;
static uint32 g_palette[256];

void HdIntro_RequestNewGame(void) {
  g_intro_pending = true;
}

static bool FileExists(const char *path) {
  FILE *f = fopen(path, "rb");
  if (!f)
    return false;
  fclose(f);
  return true;
}

static uint16 ReadLe16(const uint8 *p) {
  return (uint16)(p[0] | (p[1] << 8));
}

// Indice di colore di un pixel: ogni bit e' un piano separato del tile SNES.
static void DecodeTile(const uint8 *tin, uint32 *dst, int pitch) {
  static const uint8 kOffs[8] = {0, 1, 16, 17, 32, 33, 48, 49};
  for (int py = 0; py < 8; py++) {
    uint32 *row = dst + py * pitch;
    for (int px = 0; px < 8; px++) {
      uint8 mask = (uint8)(0x80 >> px);
      int c = 0;
      for (int b = 0; b < 8; b++)
        if (tin[kOffs[b] + 2 * py] & mask)
          c |= 1 << b;
      row[px] = 0xff000000u | g_palette[c];
    }
  }
}

// Inverte l'impacchettamento di msu1conv.c: 28x18 tile da 8x8, il tilemap
// salta 16 tile ogni 16 (le righe sono accoppiate).
static void DecodeFrame(const uint8 *frame, uint32 *dst) {
  const uint8 *tiles = frame;
  const uint8 *pal = frame + kTileBytes;

  for (int i = 0; i < 256; i++) {
    uint16 v = ReadLe16(pal + 2 * i);
    uint32 r = v & 31, g = (v >> 5) & 31, b = (v >> 10) & 31;
    r = (r << 3) | (r >> 2);
    g = (g << 3) | (g >> 2);
    b = (b << 3) | (b >> 2);
    g_palette[i] = (r << 16) | (g << 8) | b;
  }

  int tilecnt = 0;
  for (int y = 0; y < 18; y += 2) {
    for (int x = 0; x < 28; x++) {
      int t0 = tilecnt, t1 = tilecnt + 0x10;
      if (t0 * 64 + 63 < kTileBytes)
        DecodeTile(tiles + t0 * 64, dst + (y * 8) * kIntroWidth + x * 8, kIntroWidth);
      if (t1 * 64 + 63 < kTileBytes)
        DecodeTile(tiles + t1 * 64, dst + ((y + 1) * 8) * kIntroWidth + x * 8, kIntroWidth);
      tilecnt++;
      if ((tilecnt & 0xf) == 0)
        tilecnt += 0x10;
    }
  }
}

typedef struct {
  const uint8 *pcm;
  size_t size;      // byte
  size_t pos;       // byte
  int volume;       // 0-100
} IntroAudio;

static void SDLCALL IntroAudioCallback(void *userdata, Uint8 *stream, int len) {
  IntroAudio *a = (IntroAudio *)userdata;
  int16 *out = (int16 *)stream;
  int samples = len / (int)sizeof(int16);
  for (int i = 0; i < samples; i++) {
    int v = 0;
    if (a->pos + 1 < a->size) {
      v = (int16)(uint16)(a->pcm[a->pos] | (a->pcm[a->pos + 1] << 8));
      a->pos += 2;
    }
    out[i] = (int16)((v * a->volume) / 100);
  }
}

// Deriva i percorsi da g_config.msu_path: "msu/alttp_msu-" -> video
// "msu/alttp_msu1.msu" e audio "msu/alttp_msu-35.pcm".
static bool BuildPaths(const char *prefix, char **video, char **audio) {
  size_t n = strlen(prefix);
  if (n == 0)
    return false;
  *video = malloc(n + 16);
  *audio = malloc(n + 16);
  if (!*video || !*audio) {
    free(*video);
    free(*audio);
    *video = *audio = NULL;
    return false;
  }
  size_t stem = n;
  if (prefix[n - 1] == '-')
    stem--;
  memcpy(*video, prefix, stem);
  memcpy(*video + stem, "1.msu", 6);
  memcpy(*audio, prefix, n);
  memcpy(*audio + n, "35.pcm", 7);
  return true;
}

// Carica la pista 35 in memoria (circa 37 MB). NULL se non si puo'.
static uint8 *LoadPcm(const char *path, size_t *out_size) {
  *out_size = 0;
  FILE *f = fopen(path, "rb");
  if (!f)
    return NULL;
  if (fseek(f, 0, SEEK_END) != 0) {
    fclose(f);
    return NULL;
  }
  long size = ftell(f);
  if (size <= 0 || fseek(f, 0, SEEK_SET) != 0) {
    fclose(f);
    return NULL;
  }
  uint8 *pcm = malloc((size_t)size);
  if (!pcm || fread(pcm, 1, (size_t)size, f) != (size_t)size) {
    free(pcm);
    fclose(f);
    return NULL;
  }
  fclose(f);
  *out_size = (size_t)size;
  return pcm;
}

static void PlayIntro(const char *video_path, const char *audio_path) {
  FILE *f = fopen(video_path, "rb");
  fprintf(stderr, "[hd_intro] video %s: %s\n", video_path, f ? "aperto" : "non apribile");
  if (!f)
    return;
  uint8 hdr[5];
  if (fread(hdr, 1, sizeof(hdr), f) != sizeof(hdr)) {
    fprintf(stderr, "[hd_intro] header %s incompleto\n", video_path);
    fclose(f);
    return;
  }
  int frame_count = ReadLe16(hdr);
  fprintf(stderr, "[hd_intro] %s: frame_count=%d fps=%d (std_duration=%u)\n",
      video_path, frame_count, kIntroFps, hdr[2]);
  if (frame_count <= 0) {
    fprintf(stderr, "[hd_intro] frame_count non valido\n");
    fclose(f);
    return;
  }

  size_t pcm_size = 0;
  uint8 *pcm = LoadPcm(audio_path, &pcm_size);
  if (pcm)
    fprintf(stderr, "[hd_intro] PCM %s caricato: %zu byte\n", audio_path, pcm_size);
  else
    fprintf(stderr, "[hd_intro] PCM %s non caricato: video muto\n", audio_path);

  // Finestra propria sopra il gioco; se non si crea, si esce senza toccare
  // niente (l'audio del gioco non e' ancora stato messo in pausa).
  SDL_DisplayMode mode;
  int ww = 896, wh = 576;  // ripiego se il desktop non risponde
  if (SDL_GetDesktopDisplayMode(0, &mode) == 0 && mode.w > 0 && mode.h > 0) {
    ww = mode.w;
    wh = mode.h;
    fprintf(stderr, "[hd_intro] desktop %dx%d\n", ww, wh);
  } else {
    fprintf(stderr, "[hd_intro] desktop mode non disponibile (%s), uso %dx%d\n",
        SDL_GetError(), ww, wh);
  }

  SDL_Window *window = SDL_CreateWindow("The Legend of Zelda",
      SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
      ww, wh, SDL_WINDOW_BORDERLESS | SDL_WINDOW_SHOWN);
  if (!window && (ww != 896 || wh != 576)) {
    fprintf(stderr, "[hd_intro] SDL_CreateWindow %dx%d fallita (%s), riprovo 896x576\n",
        ww, wh, SDL_GetError());
    ww = 896;
    wh = 576;
    window = SDL_CreateWindow("The Legend of Zelda",
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        ww, wh, SDL_WINDOW_BORDERLESS | SDL_WINDOW_SHOWN);
  }
  if (!window) {
    fprintf(stderr, "[hd_intro] SDL_CreateWindow fallita: %s\n", SDL_GetError());
    free(pcm);
    fclose(f);
    return;
  }
  SDL_ShowWindow(window);
  SDL_RaiseWindow(window);

  // Si disegna sulla superficie della finestra: un secondo renderer si e'
  // dimostrato inaffidabile (finestra nera).
  SDL_Surface *window_surface = SDL_GetWindowSurface(window);
  if (!window_surface) {
    fprintf(stderr, "[hd_intro] SDL_GetWindowSurface fallita: %s\n", SDL_GetError());
    SDL_DestroyWindow(window);
    free(pcm);
    fclose(f);
    return;
  }

  // Scarta gli eventi gia' in coda (la conferma del nome o l'avvio della
  // partita) cosi' il video non si salta subito.
  SDL_Event drain;
  while (SDL_PollEvent(&drain)) {}

  Host_PauseAudio(true);

  IntroAudio audio = {pcm, pcm_size, 0, g_config.msuvolume};
  if (audio.volume < 0) audio.volume = 0;
  if (audio.volume > 100) audio.volume = 100;
  SDL_AudioDeviceID audio_device = 0;
  if (pcm) {
    SDL_AudioSpec want = {0}, have;
    want.freq = 44100;
    want.format = AUDIO_S16SYS;
    want.channels = 2;
    want.samples = 2048;
    want.callback = IntroAudioCallback;
    want.userdata = &audio;
    audio_device = SDL_OpenAudioDevice(NULL, 0, &want, &have, SDL_AUDIO_ALLOW_ANY_CHANGE);
    if (!audio_device) {
      fprintf(stderr, "[hd_intro] SDL_OpenAudioDevice fallita: %s\n", SDL_GetError());
    } else if (have.freq != 44100 || have.channels != 2 || have.format != AUDIO_S16SYS) {
      fprintf(stderr, "[hd_intro] audio device %d Hz, %d canali, formato %u: non compatibile col PCM 44100/2 s16, video muto\n",
          have.freq, have.channels, (unsigned)have.format);
      SDL_CloseAudioDevice(audio_device);
      audio_device = 0;
    } else {
      SDL_PauseAudioDevice(audio_device, 0);  // parte subito
    }
  } else {
    fprintf(stderr, "[hd_intro] nessun PCM: video muto\n");
  }

  uint8 *frame = malloc(kFrameBytes);
  uint32 *pixels = malloc(kIntroWidth * kIntroHeight * sizeof(uint32));
  SDL_Surface *frame_surface = NULL;
  bool quit = false;

  if (!frame || !pixels)
    fprintf(stderr, "[hd_intro] memoria insufficiente per i frame\n");

  if (frame && pixels) {
    frame_surface = SDL_CreateRGBSurfaceWithFormatFrom(pixels,
        kIntroWidth, kIntroHeight, 32, kIntroWidth * 4, SDL_PIXELFORMAT_ARGB8888);
    if (!frame_surface)
      frame_surface = SDL_CreateRGBSurfaceFrom(pixels, kIntroWidth, kIntroHeight, 32,
          kIntroWidth * 4, 0x00ff0000, 0x0000ff00, 0x000000ff, 0xff000000);
    if (!frame_surface)
      fprintf(stderr, "[hd_intro] SDL_CreateRGBSurface fallita: %s\n", SDL_GetError());
  }

  if (frame && pixels && frame_surface) {
    Uint32 start = SDL_GetTicks();
    bool logged_blit = false, logged_present = false;
    for (int i = 0; i < frame_count && !quit; i++) {
      size_t got = fread(frame, 1, kFrameBytes, f);
      if (got < kFrameBytes)
        memset(frame + got, 0, kFrameBytes - got);

      DecodeFrame(frame, pixels);

      SDL_FillRect(window_surface, NULL, SDL_MapRGB(window_surface->format, 0, 0, 0));
      int ww = window_surface->w, wh = window_surface->h;
      int dw = ww, dh = ww * kIntroHeight / kIntroWidth;
      if (dh > wh) {
        dh = wh;
        dw = wh * kIntroWidth / kIntroHeight;
      }
      SDL_Rect dst = {(ww - dw) / 2, (wh - dh) / 2, dw, dh};
      if (SDL_BlitScaled(frame_surface, NULL, window_surface, &dst) != 0 && !logged_blit) {
        fprintf(stderr, "[hd_intro] SDL_BlitScaled fallita: %s\n", SDL_GetError());
        logged_blit = true;
      }
      if (SDL_UpdateWindowSurface(window) != 0 && !logged_present) {
        fprintf(stderr, "[hd_intro] SDL_UpdateWindowSurface fallita: %s\n", SDL_GetError());
        logged_present = true;
      }

      if ((i + 1) % 60 == 0)
        fprintf(stderr, "[hd_intro] frame %d/%d\n", i + 1, frame_count);

      SDL_Event e;
      while (SDL_PollEvent(&e)) {
        switch (e.type) {
        case SDL_QUIT:
          quit = true;
          break;
        case SDL_KEYDOWN:
          if (!e.key.repeat)
            quit = true;
          break;
        case SDL_MOUSEBUTTONDOWN:
        case SDL_CONTROLLERBUTTONDOWN:
        case SDL_JOYBUTTONDOWN:
          quit = true;
          break;
        }
      }

      if (got < kFrameBytes)
        break;  // ultimo frame incompleto: niente da mostrare dopo

      Uint32 target = start + (Uint32)((uint64)(i + 1) * 1000 / kIntroFps);
      Uint32 now = SDL_GetTicks();
      if (target > now)
        SDL_Delay(target - now);
    }
  }

  if (audio_device) {
    SDL_PauseAudioDevice(audio_device, 1);
    SDL_CloseAudioDevice(audio_device);
  }
  free(frame);
  if (frame_surface)
    SDL_FreeSurface(frame_surface);
  free(pixels);
  free(pcm);
  SDL_DestroyWindow(window);
  fclose(f);
  Host_PauseAudio(false);
}

void HdIntro_PlayIfPending(void) {
  if (!g_intro_pending)
    return;
  g_intro_pending = false;

  const char *prefix = g_config.msu_path;
  if (!prefix || !*prefix)
    return;  // MSU non configurato

  char *video_path = NULL, *audio_path = NULL;
  if (!BuildPaths(prefix, &video_path, &audio_path))
    return;
  bool video_exists = FileExists(video_path);
  bool audio_exists = FileExists(audio_path);
  fprintf(stderr, "[hd_intro] video=%s esiste=%d, audio=%s esiste=%d\n",
      video_path, video_exists, audio_path, audio_exists);
  if (video_exists && audio_exists)
    PlayIntro(video_path, audio_path);
  free(video_path);
  free(audio_path);
}
