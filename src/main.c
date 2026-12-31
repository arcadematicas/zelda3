#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include <SDL.h>
#ifdef _WIN32
#include "platform/win32/volume_control.h"
#include <direct.h>
#else
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#endif

#include "snes/ppu.h"

#include "types.h"
#include "variables.h"

#include "zelda_rtl.h"
#include "zelda_cpu_infra.h"

#include "config.h"
#include "assets.h"
#include "load_gfx.h"
#include "util.h"
#include "audio.h"
#include "hd2d/states.h"
#include "hd2d/settings.h"
#include "hd2d/first_start.h"
#include "hd2d/language.h"
#include "hd2d/sound.h"
#include "hd2d/dev.h"
#include "hd2d/hd2d.h"
#include "hd2d/drama.h"
#include "hd2d/figures.h"
#include "hd2d/teleport.h"
#include "hd_achievements.h"
#include "hd_cheats.h"
#include "hd_rewind.h"
static SDL_GameController *g_gamepad;  // the last one that was plugged in

static bool g_run_without_emu = 0;

// Forwards
static bool LoadRom(const char *filename);
static void LoadLinkGraphics();
static void RenderNumber(uint8 *dst, size_t pitch, int n, bool big);
static void HandleInput(int keyCode, int modCode, bool pressed);
static void HandleCommand(uint32 j, bool pressed);
static int RemapSdlButton(int button);
static void HandleGamepadInput(int button, bool pressed);
static void HandleGamepadAxisInput(int gamepad_id, int axis, int value);
static void OpenOneGamepad(int i);
static void HandleVolumeAdjustment(int volume_adjustment);
static bool AssetsFit(void);
static void LoadAssets();
static void SwitchDirectory();

enum {
  kDefaultFullscreen = 0,
  kMaxWindowScale = 10,
  kDefaultFreq = 44100,
  kDefaultChannels = 2,
  kDefaultSamples = 2048,
};

static const char kWindowTitle[] = "The Legend of Zelda: A Link to the Past";
static uint32 g_win_flags = SDL_WINDOW_RESIZABLE;
static SDL_Window *g_window;
static int g_screen;  // 0 a window, 1 full screen, 2 a window without a frame that covers the screen
static SDL_Rect g_window_was;

static uint8 g_paused, g_turbo, g_replay_turbo = true, g_cursor = true;
static bool g_rewind_held;

// The frames for the rewind are kept only with a key for it (the pad has no
// button for it here: the shoulders are L1 and R1)
static bool RewindBound(void) {
  return Config_GetKeyForCmd(kKeys_Rewind) != 0;
}
static uint8 g_current_window_scale;
static uint8 g_gamepad_buttons;
static int g_input1_state;
static bool g_display_perf;
static int g_curr_fps;
static int g_display_refresh = 60;
static uint64 g_hr_last_counter;
static double g_hr_acc;
static int g_ppu_render_flags = 0;
static int g_snes_width, g_snes_height;
#define g_sdl_audio_mixer_volume g_hd2d_prefs.volume
static struct RendererFuncs g_renderer_funcs;
static uint32 g_gamepad_modifiers;
static uint16 g_gamepad_last_cmd[kGamepadBtn_Count];

void NORETURN Die(const char *error) {
#if defined(NDEBUG) && defined(_WIN32)
  SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, kWindowTitle, error, NULL);
#endif
  fprintf(stderr, "Error: %s\n", error);
  exit(1);
}

void ChangeWindowScale(int scale_step) {
  if (g_screen == 2 || (SDL_GetWindowFlags(g_window) & (SDL_WINDOW_FULLSCREEN_DESKTOP | SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MINIMIZED | SDL_WINDOW_MAXIMIZED)) != 0)
    return;
  int screen = SDL_GetWindowDisplayIndex(g_window);
  if (screen < 0) screen = 0;
  int max_scale = kMaxWindowScale;
  SDL_Rect bounds;
  int bt = -1, bl, bb, br;
  // note this takes into effect Windows display scaling, i.e., resolution is divided by scale factor
  if (SDL_GetDisplayUsableBounds(screen, &bounds) == 0) {
    // this call may take a while before it is reported by Windows (or not at all in my testing)
    if (SDL_GetWindowBordersSize(g_window, &bt, &bl, &bb, &br) != 0) {
      // guess based on Windows 10/11 defaults
      bl = br = bb = 1;
      bt = 31;
    }
    // Allow a scale level slightly above the max that fits on screen
    int mw = (bounds.w - bl - br + g_snes_width / 4) / g_snes_width;
    int mh = (bounds.h - bt - bb + g_snes_height / 4) / g_snes_height;
    max_scale = IntMin(mw, mh);
  }
  int new_scale = IntMax(IntMin(g_current_window_scale + scale_step, max_scale), 1);
  g_current_window_scale = new_scale;
  int w = new_scale * g_snes_width;
  int h = new_scale * g_snes_height;

  //SDL_RenderSetLogicalSize(g_renderer, w, h);
  SDL_SetWindowSize(g_window, w, h);
  if (bt >= 0) {
    // Center the window on top of the mouse
    int mx, my;
    SDL_GetGlobalMouseState(&mx, &my);
    int wx = IntMax(IntMin(mx - w / 2, bounds.x + bounds.w - bl - br - w), bounds.x + bl);
    int wy = IntMax(IntMin(my - h / 2, bounds.y + bounds.h - bt - bb - h), bounds.y + bt);
    SDL_SetWindowPosition(g_window, wx, wy);
  } else {
    SDL_SetWindowPosition(g_window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
  }
}

static int WindowScaleOfScreen(int *w, int *h) {  // the size in pixels; returns how many of them make one point, times 100
  int pw, ph;
  SDL_GetWindowSize(g_window, &pw, &ph);
  *w = pw, *h = ph;
  if (SDL_GetWindowFlags(g_window) & SDL_WINDOW_OPENGL) SDL_GL_GetDrawableSize(g_window, w, h);
  return pw > 0 ? *w * 100 / pw : 100;
}

bool Hd2dWindow_Size(int *w, int *h) {
  if (!g_window || g_screen || (SDL_GetWindowFlags(g_window) & (SDL_WINDOW_FULLSCREEN_DESKTOP | SDL_WINDOW_FULLSCREEN))) return false;
  WindowScaleOfScreen(w, h);
  return true;
}

static void SetWindowHeight(int height) {  // a 16:9 window of so many pixels, in the middle of its screen
  int w, h;
  const int scale = WindowScaleOfScreen(&w, &h);
  SDL_RestoreWindow(g_window);  // a maximized one does not change its size
  SDL_SetWindowSize(g_window, height * 16 / 9 * 100 / scale, height * 100 / scale);
  const int screen = IntMax(SDL_GetWindowDisplayIndex(g_window), 0);
  SDL_SetWindowPosition(g_window, SDL_WINDOWPOS_CENTERED_DISPLAY(screen), SDL_WINDOWPOS_CENTERED_DISPLAY(screen));
}

void Hd2dWindow_Step(int by) {  // by 0: the next one, after the largest the smallest
  static const int kHeights[] = { 540, 720, 900, 1080, 1260, 1440, 1800, 2160 };
  int w, h;
  if (!Hd2dWindow_Size(&w, &h)) return;
  const int scale = WindowScaleOfScreen(&w, &h);
  SDL_Rect r;
  if (SDL_GetDisplayUsableBounds(IntMax(SDL_GetWindowDisplayIndex(g_window), 0), &r) != 0) return;
  int fits[countof(kHeights)], n = 0;
  for (int i = 0; i < (int)countof(kHeights); i++)
    if (kHeights[i] * 16 / 9 * 100 / scale <= r.w && kHeights[i] * 100 / scale <= r.h) fits[n++] = kHeights[i];
  if (!n) return;
  int to = -1;
  if (by < 0) { for (int i = 0; i < n; i++) if (fits[i] < h) to = fits[i]; }
  else for (int i = n - 1; i >= 0; i--) if (fits[i] > h) to = fits[i];
  if (to < 0 && by == 0) to = fits[0];
  if (to < 0) return;
  SetWindowHeight(g_hd2d_prefs.window_h = to);
}

// Widescreen from the menu: the PPU gets the extra side space, and the picture its new width.
void Hd2dAspect_Apply(void) {
  const int aspect = IntMin(IntMax(g_hd2d_prefs.aspect, 0), 3);
  const int h = g_config.extend_y ? 240 : 224;
  int extra = 0;
  if (aspect == 1) extra = (h * 16 / 9 - 256) / 2;
  else if (aspect == 2) extra = (h * 16 / 10 - 256) / 2;
  else if (aspect == 3) extra = (h * 18 / 9 - 256) / 2;
  extra = UintMin(extra, kPpuExtraLeftRight);
  g_config.extended_aspect_ratio = extra;
  const uint32 bits = kFeatures0_ExtendScreen64 | kFeatures0_WidescreenVisualFixes;
  if (extra) g_config.features0 |= bits;
  else g_config.features0 &= ~bits;
  g_wanted_zelda_features = g_config.features0;
  if (g_zenv.ppu) g_zenv.ppu->extraLeftRight = extra;
  g_snes_width = extra * 2 + 256;
  g_snes_height = h;
  if (g_window && !g_screen && !g_hd2d_prefs.window_h) ChangeWindowScale(0);
}

// Refresh rate of the monitor that holds the window, for drawing faster than 60 Hz.
static void UpdateDisplayRefresh(void) {
  SDL_DisplayMode mode;
  int display = SDL_GetWindowDisplayIndex(g_window);
  if (SDL_GetCurrentDisplayMode(display < 0 ? 0 : display, &mode) == 0 && mode.refresh_rate > 0)
    g_display_refresh = mode.refresh_rate;
}

static bool HighRefreshActive(void) {
  return g_hd2d_prefs.high_refresh && g_display_refresh > 62;
}

void Hd2dHighRefresh_Reset(void) { g_hr_last_counter = 0, g_hr_acc = 0; }

// Some features of screens and other programs only work with 2: there the graphics driver never takes the screen for itself.
static void SetScreen(int to) {
  if (to == g_screen) return;
  if (g_screen == 1) {
    g_win_flags &= ~SDL_WINDOW_FULLSCREEN_DESKTOP;
    SDL_SetWindowFullscreen(g_window, 0);
  } else if (g_screen == 2) {
    SDL_SetWindowBordered(g_window, (g_win_flags & SDL_WINDOW_BORDERLESS) == 0);
    SDL_SetWindowResizable(g_window, true);
    SDL_SetWindowSize(g_window, g_window_was.w, g_window_was.h);
    SDL_SetWindowPosition(g_window, g_window_was.x, g_window_was.y);
  }
  if (to == 1) {
    g_win_flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
    SDL_SetWindowFullscreen(g_window, SDL_WINDOW_FULLSCREEN_DESKTOP);
  } else if (to == 2) {
    const int screen = SDL_GetWindowDisplayIndex(g_window);
    SDL_Rect r;
    SDL_RestoreWindow(g_window);  // a maximized one does not change its size
    SDL_GetWindowPosition(g_window, &g_window_was.x, &g_window_was.y);
    SDL_GetWindowSize(g_window, &g_window_was.w, &g_window_was.h);
    if (SDL_GetDisplayBounds(screen < 0 ? 0 : screen, &r) != 0) { g_screen = g_hd2d_prefs.fullscreen = 0; return; }
#ifdef _WIN32
    r.h++;  // drivers treat a window of exactly this size as full screen
#endif
    SDL_SetWindowResizable(g_window, false);
    SDL_SetWindowBordered(g_window, false);
    SDL_SetWindowPosition(g_window, r.x, r.y);
    SDL_SetWindowSize(g_window, r.w, r.h);
  }
  g_screen = to;
  g_cursor = !to;
  SDL_ShowCursor(g_cursor);
}

#define RESIZE_BORDER 20
static SDL_HitTestResult HitTestCallback(SDL_Window *win, const SDL_Point *pt, void *data) {
  uint32 flags = SDL_GetWindowFlags(win);
  if (g_screen == 2 || (flags & SDL_WINDOW_FULLSCREEN_DESKTOP) != 0 || (flags & SDL_WINDOW_FULLSCREEN) != 0)
    return SDL_HITTEST_NORMAL;

  if ((SDL_GetModState() & KMOD_CTRL) != 0)
    return SDL_HITTEST_DRAGGABLE;

  int w, h;
  SDL_GetWindowSize(win, &w, &h);

  if (pt->y < RESIZE_BORDER) {
    return (pt->x < RESIZE_BORDER) ? SDL_HITTEST_RESIZE_TOPLEFT :
           (pt->x >= w - RESIZE_BORDER) ? SDL_HITTEST_RESIZE_TOPRIGHT : SDL_HITTEST_RESIZE_TOP;
  } else if (pt->y >= h - RESIZE_BORDER) {
    return (pt->x < RESIZE_BORDER) ? SDL_HITTEST_RESIZE_BOTTOMLEFT :
           (pt->x >= w - RESIZE_BORDER) ? SDL_HITTEST_RESIZE_BOTTOMRIGHT : SDL_HITTEST_RESIZE_BOTTOM;
  } else {
    if (pt->x < RESIZE_BORDER) {
      return SDL_HITTEST_RESIZE_LEFT;
    } else if (pt->x >= w - RESIZE_BORDER) {
      return SDL_HITTEST_RESIZE_RIGHT;
    }
  }
  return SDL_HITTEST_NORMAL;
}

static void DrawPpuFrameWithPerf() {
  int render_scale = PpuGetCurrentRenderScale(g_zenv.ppu, g_ppu_render_flags);
  uint8 *pixel_buffer = 0;
  int pitch = 0;

  g_renderer_funcs.BeginDraw(g_snes_width * render_scale,
                             g_snes_height * render_scale,
                             &pixel_buffer, &pitch);
  if (g_display_perf || g_config.display_perf_title) {
    static float history[64], average;
    static int history_pos;
    uint64 before = SDL_GetPerformanceCounter();
    ZeldaDrawPpuFrame(pixel_buffer, pitch, g_ppu_render_flags);
    uint64 after = SDL_GetPerformanceCounter();
    float v = (double)SDL_GetPerformanceFrequency() / (after - before);
    average += v - history[history_pos];
    history[history_pos] = v;
    history_pos = (history_pos + 1) & 63;
    g_curr_fps = average * (1.0f / 64);
  } else {
    ZeldaDrawPpuFrame(pixel_buffer, pitch, g_ppu_render_flags);
  }
  if (g_display_perf && g_config.output_method != kOutputMethod_OpenGL && g_config.output_method != kOutputMethod_OpenGL_ES)  // there Hd2d_DrawNotice shows it
    RenderNumber(pixel_buffer + pitch * render_scale, pitch, g_curr_fps, render_scale == 4);
  g_renderer_funcs.EndDraw();
}

static void SettingsKey(int key, int cmd);
static SDL_mutex *g_audio_mutex;
static uint8 *g_audiobuffer, *g_audiobuffer_cur, *g_audiobuffer_end;
static int g_frames_per_block;
static uint8 g_audio_channels;

static void SDLCALL AudioCallback(void *userdata, Uint8 *stream, int len) {
  if (SDL_LockMutex(g_audio_mutex)) Die("Mutex lock failed!");
  while (len != 0) {
    if (g_audiobuffer_end - g_audiobuffer_cur == 0) {
      ZeldaRenderAudio((int16*)g_audiobuffer, g_frames_per_block, g_audio_channels);
      g_audiobuffer_cur = g_audiobuffer;
      g_audiobuffer_end = g_audiobuffer + g_frames_per_block * g_audio_channels * sizeof(int16);
    }
    int n = IntMin(len, g_audiobuffer_end - g_audiobuffer_cur);
    if (g_sdl_audio_mixer_volume == SDL_MIX_MAXVOLUME) {
      memcpy(stream, g_audiobuffer_cur, n);
    } else {
      SDL_memset(stream, 0, n);
      SDL_MixAudioFormat(stream, g_audiobuffer_cur, AUDIO_S16, n, g_sdl_audio_mixer_volume);
    }
    g_audiobuffer_cur += n;
    stream += n;
    len -= n;
  }

  ZeldaDiscardUnusedAudioFrames();
  SDL_UnlockMutex(g_audio_mutex);
}

// State for sdl renderer
static SDL_Renderer *g_renderer;
static SDL_Texture *g_texture;
static SDL_Rect g_sdl_renderer_rect;

static bool SdlRenderer_Init(SDL_Window *window) {

  if (g_config.shader)
    fprintf(stderr, "Warning: Shaders are supported only with the OpenGL backend\n");

  SDL_Renderer *renderer = SDL_CreateRenderer(g_window, -1,
                                              g_config.output_method == kOutputMethod_SDLSoftware ? SDL_RENDERER_SOFTWARE :
                                              SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
  if (renderer == NULL) {
    printf("Failed to create renderer: %s\n", SDL_GetError());
    return false;
  }
  SDL_RendererInfo renderer_info;
  SDL_GetRendererInfo(renderer, &renderer_info);
  if (kDebugFlag) {
    printf("Supported texture formats:");
    for (int i = 0; i < renderer_info.num_texture_formats; i++)
      printf(" %s", SDL_GetPixelFormatName(renderer_info.texture_formats[i]));
    printf("\n");
  }
  g_renderer = renderer;
  if (!g_config.ignore_aspect_ratio)
    SDL_RenderSetLogicalSize(renderer, g_snes_width, g_snes_height);
  if (g_config.linear_filtering)
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "best");

  int tex_mult = (g_ppu_render_flags & kPpuRenderFlags_4x4Mode7) ? 4 : 1;
  g_texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING,
                                g_snes_width * tex_mult, g_snes_height * tex_mult);
  if (g_texture == NULL) {
    printf("Failed to create texture: %s\n", SDL_GetError());
    return false;
  }
  return true;
}

static void SdlRenderer_Destroy() {
  SDL_DestroyTexture(g_texture);
  SDL_DestroyRenderer(g_renderer);
}

static void SdlRenderer_BeginDraw(int width, int height, uint8 **pixels, int *pitch) {
  g_sdl_renderer_rect.w = width;
  g_sdl_renderer_rect.h = height;
  if (SDL_LockTexture(g_texture, &g_sdl_renderer_rect, (void **)pixels, pitch) != 0) {
    printf("Failed to lock texture: %s\n", SDL_GetError());
    return;
  }
}

static void SdlRenderer_EndDraw() {

//  uint64 before = SDL_GetPerformanceCounter();
  SDL_UnlockTexture(g_texture);
//  uint64 after = SDL_GetPerformanceCounter();
//  float v = (double)(after - before) / SDL_GetPerformanceFrequency();
//  printf("%f ms\n", v * 1000);
  SDL_RenderClear(g_renderer);
  SDL_RenderCopy(g_renderer, g_texture, &g_sdl_renderer_rect, NULL);
  SDL_RenderPresent(g_renderer); // vsyncs to 60 FPS?
}

static const struct RendererFuncs kSdlRendererFuncs  = {
  &SdlRenderer_Init,
  &SdlRenderer_Destroy,
  &SdlRenderer_BeginDraw,
  &SdlRenderer_EndDraw,
};

void OpenGLRenderer_Create(struct RendererFuncs *funcs, bool use_opengl_es);

#undef main
int main(int argc, char** argv) {
  argc--, argv++;
  const char *config_file = NULL;
  if (argc >= 2 && strcmp(argv[0], "--config") == 0) {
    config_file = argv[1];
    argc -= 2, argv += 2;
  } else {
    SwitchDirectory();
  }
  ParseConfigFile(config_file);
  if (argc >= 1 && strcmp(argv[0], "--hd2d-dev") == 0) SDL_setenv("HD2D_DEV", "1", 1);
  Hd2dSettings_Load();
  if (argc >= 1 && strcmp(argv[0], "--prepare") == 0) return Hd2dFirstStart_Silent(argc - 1, argv + 1, AssetsFit());
  if (Hd2dFirstStart_Needed() && !Hd2dFirstStart()) return 1;
  LoadAssets();
  LoadLinkGraphics();
  LinkFigures_Load();
  LinkFigures_Use(LinkFigures_Find(g_hd2d_prefs.figure));

  ZeldaInitialize();
  Hd2dAspect_Apply();


  // Delay actually setting those features in ram until any snapshots finish playing.
  g_wanted_zelda_features = g_config.features0;

  g_ppu_render_flags = g_config.new_renderer * kPpuRenderFlags_NewRenderer |
                       g_config.enhanced_mode7 * kPpuRenderFlags_4x4Mode7 |
                       g_config.extend_y * kPpuRenderFlags_Height240 |
                       g_config.no_sprite_limits * kPpuRenderFlags_NoSpriteLimits;
  ZeldaEnableMsu(g_config.enable_msu);
  Hd2dLanguage_Start();

  if (argc >= 1 && strcmp(argv[0], "--hd2d-dev") == 0) {
    g_audio_mutex = SDL_CreateMutex();
    return Hd2dDev_Main(argc - 1, argv + 1);
  }
  bool show_stats = false;
  if (argc >= 1 && strcmp(argv[0], "--stats") == 0) {
    show_stats = true;
    argc--, argv++;
  }
  const char *press_keys = NULL;
  if (argc >= 2 && strcmp(argv[0], "--press") == 0) {
    press_keys = argv[1];
    argc -= 2, argv += 2;
  }
  // --slot <n>: start with a saved state instead of the title screen
  int start_slot = -1;
  if (argc >= 2 && strcmp(argv[0], "--slot") == 0) {
    start_slot = atoi(argv[1]);
    argc -= 2, argv += 2;
  }

  if (g_hd2d_prefs.fullscreen == 1) g_screen = 1;
  if (g_hd2d_prefs.fullscreen == 1 && g_config.fullscreen != 2)
    g_win_flags ^= SDL_WINDOW_FULLSCREEN_DESKTOP;
  else if (g_hd2d_prefs.fullscreen == 1)
    g_win_flags ^= SDL_WINDOW_FULLSCREEN;

  // Window scale (1=100%, 2=200%, 3=300%, etc.)
  g_current_window_scale = (g_config.window_scale == 0) ? 2 : IntMin(g_config.window_scale, kMaxWindowScale);

  // audio_freq: Use common sampling rates (see user config file. values higher than 48000 are not supported.)
  if (g_config.audio_freq < 11025 || g_config.audio_freq > 48000)
    g_config.audio_freq = kDefaultFreq;

  // Currently, the SPC/DSP implementation only supports up to stereo.
  if (g_config.audio_channels < 1 || g_config.audio_channels > 2)
    g_config.audio_channels = kDefaultChannels;

  // audio_samples: power of 2
  if (g_config.audio_samples <= 0 || ((g_config.audio_samples & (g_config.audio_samples - 1)) != 0))
    g_config.audio_samples = kDefaultSamples;

  // set up SDL
  if(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER) != 0) {
    printf("Failed to init SDL: %s\n", SDL_GetError());
    return 1;
  }

  bool custom_size  = g_config.window_width != 0 && g_config.window_height != 0;
  int window_width  = custom_size ? g_config.window_width  : g_current_window_scale * g_snes_width;
  int window_height = custom_size ? g_config.window_height : g_current_window_scale * g_snes_height;

  if (g_config.output_method == kOutputMethod_OpenGL ||
      g_config.output_method == kOutputMethod_OpenGL_ES) {
    g_win_flags |= SDL_WINDOW_OPENGL | SDL_WINDOW_ALLOW_HIGHDPI;
    OpenGLRenderer_Create(&g_renderer_funcs, (g_config.output_method == kOutputMethod_OpenGL_ES));
  } else {
    g_renderer_funcs = kSdlRendererFuncs;
  }

  SDL_Window* window = SDL_CreateWindow(kWindowTitle, SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, window_width, window_height, g_win_flags);
  if(window == NULL) {
    printf("Failed to create window: %s\n", SDL_GetError());
    return 1;
  }
  g_window = window;
  SDL_SetWindowHitTest(window, HitTestCallback, NULL);
  if (g_hd2d_prefs.window_h && !g_hd2d_prefs.fullscreen) SetWindowHeight(g_hd2d_prefs.window_h);
  SetScreen(g_hd2d_prefs.fullscreen);
  UpdateDisplayRefresh();

  if (!g_renderer_funcs.Initialize(window))
    return 1;

  SDL_AudioDeviceID device = 0;
  SDL_AudioSpec want = { 0 }, have;
  g_audio_mutex = SDL_CreateMutex();
  if (!g_audio_mutex) Die("No mutex");

  if (g_config.enable_audio) {
    want.freq = g_config.audio_freq;
    want.format = AUDIO_S16;
    want.channels = g_config.audio_channels;
    want.samples = g_config.audio_samples;
    want.callback = &AudioCallback;
    device = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
    if (device == 0) {
      printf("Failed to open audio device: %s\n", SDL_GetError());
      return 1;
    }
    g_audio_channels = have.channels;
    g_frames_per_block = (534 * have.freq) / 32000;
    g_audiobuffer = malloc(g_frames_per_block * have.channels * sizeof(int16));
  }

  if (argc >= 1 && !g_run_without_emu)
    LoadRom(argv[0]);

#if defined(_WIN32)
  _mkdir("saves");
#else
  mkdir("saves", 0755);
#endif
  if (g_hd2d_prefs.game_language >= 0) Hd2dSettings_Save();  // chosen at the first start, when there was no folder yet

  ZeldaReadSram();
  HdAchievements_Init();

  for (int i = 0; i < SDL_NumJoysticks(); i++)
    OpenOneGamepad(i);

  bool running = true;
  SDL_Event event;
  uint32 lastTick = SDL_GetTicks();
  uint32 curTick = 0;
  uint32 frameCtr = 0;
  bool audiopaused = true;

  if (g_config.autosave)
    HandleCommand(kKeys_Load + 0, true);
  if (start_slot >= 0 && start_slot < 256)  // also those without a key
    SaveLoadSlot(kSaveLoad_Load, start_slot);
  if (start_slot < 0) Hd2d_ShowHint();
  if (press_keys)
    Hd2dDev_PressKeys(press_keys);

  while(running) {
    while(SDL_PollEvent(&event)) {
      switch(event.type) {
      case SDL_CONTROLLERDEVICEREMOVED:
        if (g_gamepad && SDL_GameControllerFromInstanceID(event.cdevice.which) == g_gamepad) SDL_GameControllerClose(g_gamepad), g_gamepad = NULL;
        break;
      case SDL_CONTROLLERDEVICEADDED:
        OpenOneGamepad(event.cdevice.which);
        break;
      case SDL_CONTROLLERAXISMOTION:
        HandleGamepadAxisInput(event.caxis.which, event.caxis.axis, event.caxis.value);
        break;
      case SDL_CONTROLLERBUTTONDOWN:
      case SDL_CONTROLLERBUTTONUP: {
        int b = RemapSdlButton(event.cbutton.button);
        if (b >= 0)
          HandleGamepadInput(b, event.type == SDL_CONTROLLERBUTTONDOWN);
        break;
      }
      case SDL_MOUSEWHEEL:
        if (SDL_GetModState() & KMOD_CTRL && event.wheel.y != 0)
          ChangeWindowScale(event.wheel.y > 0 ? 1 : -1);
        break;
      case SDL_MOUSEBUTTONDOWN:
        if (event.button.button == SDL_BUTTON_LEFT && event.button.state == SDL_PRESSED && event.button.clicks == 2) {
          if (g_screen == 0 && (g_win_flags & SDL_WINDOW_FULLSCREEN_DESKTOP) == 0 && (g_win_flags & SDL_WINDOW_FULLSCREEN) == 0 && SDL_GetModState() & KMOD_SHIFT) {
            g_win_flags ^= SDL_WINDOW_BORDERLESS;
            SDL_SetWindowBordered(g_window, (g_win_flags & SDL_WINDOW_BORDERLESS) == 0);
          }
        }
        break;
      case SDL_KEYDOWN:
        if (event.key.repeat && event.key.keysym.sym == SDLK_ESCAPE) break;
        HandleInput(event.key.keysym.sym, event.key.keysym.mod, true);
        break;
      case SDL_KEYUP:
        HandleInput(event.key.keysym.sym, event.key.keysym.mod, false);
        break;
      case SDL_DROPFILE:  // a ROM in another language
        Hd2dLanguage_Drop(event.drop.file);
        SDL_free(event.drop.file);
        break;
      case SDL_QUIT:
        running = false;
        break;
      }
    }

    Hd2dLanguage_Frame();
    if ((frameCtr & 127) == 0) UpdateDisplayRefresh();
    if (g_paused != audiopaused) {
      audiopaused = g_paused;
      if (device)
        SDL_PauseAudioDevice(device, audiopaused);
    }

    {  // a slot chosen in the menu
      bool save;
      int slot;
      if (Hd2dStates_Take(&save, &slot))
        HandleCommand((save ? kKeys_Save : kKeys_Load) + slot, true);
    }

    if (g_paused) {
      Hd2dHighRefresh_Reset();
      SDL_Delay(16);
      continue;
    }

    static int stick;
    if (Hd2dSettings_Open()) {
      for (int k = 0; k < 4; k++)  // the stick works there as well
        if (g_gamepad_buttons & ~stick & 0x10 << k) SettingsKey(0, kKeys_Controls + k);
      stick = g_gamepad_buttons;
      DrawPpuFrameWithPerf();
      SDL_Delay(12);
      Hd2dHighRefresh_Reset();
      lastTick = SDL_GetTicks();
      continue;
    }

    // Rewind held: one game frame back for each frame shown, 60 per second
    // (at the oldest frame kept the game stays still); released, the game
    // goes on from there. When drawing takes longer than a frame, more than
    // one goes back for each drawn
    static uint64 rewind_next;  // when the next frame back is due
    if (g_rewind_held) {
      uint64 freq = SDL_GetPerformanceFrequency(), now = SDL_GetPerformanceCounter();
      if (rewind_next == 0 || now > rewind_next + freq / 4)
        rewind_next = now;
      int steps = 0;
      do {
        SDL_LockMutex(g_audio_mutex);
        Rewind_Step();
        SDL_UnlockMutex(g_audio_mutex);
        rewind_next += freq / 60;
        now = SDL_GetPerformanceCounter();
      } while (++steps < 3 && now > rewind_next);
      DrawPpuFrameWithPerf();
      now = SDL_GetPerformanceCounter();
      if (now < rewind_next)
        SDL_Delay((uint32)((rewind_next - now) * 1000 / freq));
      lastTick = SDL_GetTicks();
      continue;
    }
    rewind_next = 0;
    SDL_LockMutex(g_audio_mutex);
    Rewind_End();
    SDL_UnlockMutex(g_audio_mutex);

    // Above 60 Hz the game still steps at 60 Hz, while each screen refresh draws a picture.
    if (HighRefreshActive() && !g_turbo) {
      uint64 now = SDL_GetPerformanceCounter();
      const double freq = (double)SDL_GetPerformanceFrequency();
      if (g_hr_last_counter == 0) g_hr_last_counter = now;
      g_hr_acc += (now - g_hr_last_counter) / freq;
      g_hr_last_counter = now;
      const double kFramePeriod = 1.0 / 60.0;
      if (g_hr_acc > kFramePeriod * 4) g_hr_acc = kFramePeriod * 4;  // no endless catch-up after a stall
      int frames = 0;
      while (g_hr_acc >= kFramePeriod && frames < 3) {
        int hr_inputs = g_input1_state;
        if (g_input1_state & 0xf0) g_gamepad_buttons = 0;
        hr_inputs |= g_gamepad_buttons;
        SDL_LockMutex(g_audio_mutex);
        ZeldaRunFrame(hr_inputs);
        if (RewindBound()) Rewind_Record();
        HdAchievements_OnFrame();
        Hd2dDrama_Frame();
        Hd2dSound_Frame();
        int rumble_ms;
        const float rumble = Hd2dDrama_Rumble(&rumble_ms);
        if (rumble > 0 && g_gamepad) SDL_GameControllerRumble(g_gamepad, (Uint16)(rumble * 52000), (Uint16)(rumble * 30000), rumble_ms);
        SDL_UnlockMutex(g_audio_mutex);
        frameCtr++;
        g_hr_acc -= kFramePeriod;
        frames++;
      }
      DrawPpuFrameWithPerf();
      if (g_config.display_perf_title) {
        char title[60];
        snprintf(title, sizeof(title), "%s | FPS: %d", kWindowTitle, g_curr_fps);
        SDL_SetWindowTitle(g_window, title);
      }
      // With VSync off, keep the monitor's pace instead of filling the frame with draws.
      if (g_config.disable_frame_delay || !g_hd2d_prefs.vsync) {
        const double spent = (SDL_GetPerformanceCounter() - now) / freq;
        const double interval = 1.0 / g_display_refresh;
        if (spent < interval * 0.5) SDL_Delay((uint32)((interval * 0.5 - spent) * 1000.0));
      }
      lastTick = SDL_GetTicks();
      continue;
    }

    // Clear gamepad inputs when joypad directional inputs to avoid wonkiness
    int inputs = g_input1_state;
    if (g_input1_state & 0xf0)
      g_gamepad_buttons = 0;
    inputs |= g_gamepad_buttons;

    SDL_LockMutex(g_audio_mutex);
    bool is_replay = ZeldaRunFrame(inputs);
    if (RewindBound()) Rewind_Record();
    HdAchievements_OnFrame();
    Hd2dDrama_Frame();
    Hd2dSound_Frame();
    int rumble_ms;
    const float rumble = Hd2dDrama_Rumble(&rumble_ms);
    if (rumble > 0 && g_gamepad) SDL_GameControllerRumble(g_gamepad, (Uint16)(rumble * 52000), (Uint16)(rumble * 30000), rumble_ms);
    SDL_UnlockMutex(g_audio_mutex);

    frameCtr++;

    if ((g_turbo ^ (is_replay & g_replay_turbo)) && (frameCtr & (g_turbo ? 0xf : 0x7f)) != 0) {
      Hd2dHighRefresh_Reset();
      continue;
    }

    // One game step belongs to one picture. If drawing cannot keep up, leave out
    // pictures instead of slowing down the game.
    static int skipped;
    bool draw = g_config.disable_frame_delay || (int)(SDL_GetTicks() - lastTick) < 17 || skipped >= 3;
    skipped = draw ? 0 : skipped + 1;
    uint64 draw_start = SDL_GetPerformanceCounter();
    if (draw)
      DrawPpuFrameWithPerf();
    if (show_stats)
      Hd2dDev_Stats((SDL_GetPerformanceCounter() - draw_start) * 1000.0 / SDL_GetPerformanceFrequency(), draw);

    if (g_config.display_perf_title) {
      char title[60];
      snprintf(title, sizeof(title), "%s | FPS: %d", kWindowTitle, g_curr_fps);
      SDL_SetWindowTitle(g_window, title);
    }

    // if vsync isn't working, delay manually
    curTick = SDL_GetTicks();

    if (!g_config.disable_frame_delay) {
      static const uint8 delays[3] = { 17, 17, 16 }; // 60 fps
      lastTick += delays[frameCtr % 3];

      if (lastTick > curTick) {
        uint32 delta = lastTick - curTick;
        if (delta > 500) {
          lastTick = curTick - 500;
          delta = 500;
        }
//        printf("Sleeping %d\n", delta);
        SDL_Delay(delta);
      } else if (curTick - lastTick > 100) {
        lastTick = curTick;
      }
    }
  }
  if (g_config.autosave)
    HandleCommand(kKeys_Save + 0, true);

  // clean sdl
  if (g_config.enable_audio) {
    SDL_PauseAudioDevice(device, 1);
    SDL_CloseAudioDevice(device);
  }

  SDL_DestroyMutex(g_audio_mutex);
  free(g_audiobuffer);

  g_renderer_funcs.Destroy();

  SDL_DestroyWindow(window);
  SDL_Quit();
  //SaveConfigFile();
  return 0;
}

static void RenderDigit(uint8 *dst, size_t pitch, int digit, uint32 color, bool big) {
  static const uint8 kFont[] = {
    0x1c, 0x36, 0x63, 0x63, 0x63, 0x63, 0x63, 0x63, 0x36, 0x1c,
    0x18, 0x1c, 0x1e, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x7e,
    0x3e, 0x63, 0x60, 0x30, 0x18, 0x0c, 0x06, 0x03, 0x63, 0x7f,
    0x3e, 0x63, 0x60, 0x60, 0x3c, 0x60, 0x60, 0x60, 0x63, 0x3e,
    0x30, 0x38, 0x3c, 0x36, 0x33, 0x7f, 0x30, 0x30, 0x30, 0x78,
    0x7f, 0x03, 0x03, 0x03, 0x3f, 0x60, 0x60, 0x60, 0x63, 0x3e,
    0x1c, 0x06, 0x03, 0x03, 0x3f, 0x63, 0x63, 0x63, 0x63, 0x3e,
    0x7f, 0x63, 0x60, 0x60, 0x30, 0x18, 0x0c, 0x0c, 0x0c, 0x0c,
    0x3e, 0x63, 0x63, 0x63, 0x3e, 0x63, 0x63, 0x63, 0x63, 0x3e,
    0x3e, 0x63, 0x63, 0x63, 0x7e, 0x60, 0x60, 0x60, 0x30, 0x1e,
  };
  const uint8 *p = kFont + digit * 10;
  if (!big) {
    for (int y = 0; y < 10; y++, dst += pitch) {
      int v = *p++;
      for (int x = 0; v; x++, v >>= 1) {
        if (v & 1)
          ((uint32 *)dst)[x] = color;
      }
    }
  } else {
    for (int y = 0; y < 10; y++, dst += pitch * 2) {
      int v = *p++;
      for (int x = 0; v; x++, v >>= 1) {
        if (v & 1) {
          ((uint32 *)dst)[x * 2 + 1] = ((uint32 *)dst)[x * 2] = color;
          ((uint32 *)(dst+pitch))[x * 2 + 1] = ((uint32 *)(dst + pitch))[x * 2] = color;
        }
      }
    }
  }
}

static void RenderNumber(uint8 *dst, size_t pitch, int n, bool big) {
  char buf[32], *s;
  int i;
  sprintf(buf, "%d", n);
  for (s = buf, i = 2 * 4; *s; s++, i += 8 * 4)
    RenderDigit(dst + ((pitch + i + 4) << big), pitch, *s - '0', 0x404040, big);
  for (s = buf, i = 2 * 4; *s; s++, i += 8 * 4)
    RenderDigit(dst + (i << big), pitch, *s - '0', 0xffffff, big);
}

static void HandleCommand_Locked(uint32 j, bool pressed);

static void HandleCommand(uint32 j, bool pressed) {
  if (j <= kKeys_Controls_Last) {
    static const uint8 kKbdRemap[] = { 0, 4, 5, 6, 7, 2, 3, 8, 0, 9, 1, 10, 11 };
    if (pressed)
      g_input1_state |= 1 << kKbdRemap[j];
    else
      g_input1_state &= ~(1 << kKbdRemap[j]);
    return;
  }

  if (j == kKeys_Turbo) {
    g_turbo = pressed;
    return;
  }

  if (j == kKeys_Rewind) {  // held: the main loop goes back
    g_rewind_held = pressed;
    return;
  }

  // Everything that might access audio state
  // (like SaveLoad and Reset) must have the lock.
  SDL_LockMutex(g_audio_mutex);
  HandleCommand_Locked(j, pressed);
  SDL_UnlockMutex(g_audio_mutex);
}

void ZeldaApuLock() {
  SDL_LockMutex(g_audio_mutex);
}

void ZeldaApuUnlock() {
  SDL_UnlockMutex(g_audio_mutex);
}


static void HandleCommand_Locked(uint32 j, bool pressed) {
  if (!pressed)
    return;
  if (j <= kKeys_Load_Last) {
    SaveLoadSlot(kSaveLoad_Load, j - kKeys_Load);
  } else if (j <= kKeys_Save_Last) {
    SaveLoadSlot(kSaveLoad_Save, j - kKeys_Save);
  } else if (j <= kKeys_Replay_Last) {
    SaveLoadSlot(kSaveLoad_Replay, j - kKeys_Replay);
  } else if (j <= kKeys_LoadRef_Last) {
    SaveLoadSlot(kSaveLoad_Load, 256 + j - kKeys_LoadRef);
  } else if (j <= kKeys_ReplayRef_Last) {
    SaveLoadSlot(kSaveLoad_Replay, 256 + j - kKeys_ReplayRef);
  } else {
    switch (j) {
    // cheats: the keys work only when turned on in the settings menu
    case kKeys_CheatLife: if (g_hd2d_prefs.cheat_refill) PatchCommand('w'); break;
    case kKeys_CheatEquipment: if (g_hd2d_prefs.cheat_refill) PatchCommand('W'); break;
    case kKeys_CheatKeys: if (g_hd2d_prefs.cheat_key) PatchCommand('o'); break;
    case kKeys_CheatWalkThroughWalls: if (g_hd2d_prefs.cheat_clip) PatchCommand('E'); break;
    case kKeys_CheatKillLink: Cheats_RequestKill(); break;
    case kKeys_ClearKeyLog: PatchCommand('k'); break;
    case kKeys_StopReplay: PatchCommand('l'); break;
    case kKeys_Settings: Hd2dSettings_Ask(); break;
    case kKeys_Fullscreen: {  // back to the one of both that was used last
      static int last = 1;
      if (g_screen) last = g_screen;
      SetScreen(g_hd2d_prefs.fullscreen = g_screen ? 0 : last);
      break;
    }
    case kKeys_Reset:
      ZeldaReset(true);
      break;
    case kKeys_Pause: g_paused = !g_paused; break;
    case kKeys_PauseDimmed:
      g_paused = !g_paused;
      // SDL_RenderPresent may not be called more than once per frame.
      // Seems to work on Windows still. Temporary measure until it's fixed.
#ifdef _WIN32
      if (g_paused) {
        SDL_SetRenderDrawBlendMode(g_renderer, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(g_renderer, 0, 0, 0, 159);
        SDL_RenderFillRect(g_renderer, NULL);
        SDL_RenderPresent(g_renderer);
      }
#endif
      break;
    case kKeys_ReplayTurbo: g_replay_turbo = !g_replay_turbo; break;
    case kKeys_WindowBigger: ChangeWindowScale(1); break;
    case kKeys_WindowSmaller: ChangeWindowScale(-1); break;
    case kKeys_DisplayPerf: g_display_perf ^= 1, Hd2d_ToggleFps(), Hd2dSettings_Save(); break;
    case kKeys_ToggleRenderer: g_ppu_render_flags ^= kPpuRenderFlags_NewRenderer; break;
    case kKeys_ToggleHd2d: Hd2d_Toggle(), Hd2dSettings_Save(); break;
    case kKeys_ToggleHd2dFilters: Hd2d_ToggleFilters(), Hd2dSettings_Save(); break;
    case kKeys_ToggleHd2dEffects: Hd2d_ToggleEffects(), Hd2dSettings_Save(); break;
    case kKeys_VolumeUp:
    case kKeys_VolumeDown: HandleVolumeAdjustment(j == kKeys_VolumeUp ? 1 : -1), Hd2dSettings_Save(); break;
    default: assert(0);
    }
  }
}

// The settings may touch the sound.
static void SettingsKey(int key, int cmd) {
  SDL_LockMutex(g_audio_mutex);
  Hd2dSettings_Key(key, cmd);
  SDL_UnlockMutex(g_audio_mutex);
  SetScreen(g_hd2d_prefs.fullscreen);
  UpdateDisplayRefresh();
}

static void HandleInput(int keyCode, int keyMod, bool pressed) {
  int j = FindCmdForSdlKey(keyCode, keyMod);
  // A key may be let go while Shift, Ctrl or Alt is down, as with Alt+Tab. What it held must still end.
  if (!pressed && !j)
    j = FindCmdForSdlKey(keyCode, 0);
  if (pressed && Hd2dSettings_Open() && j != kKeys_Fullscreen) {
    SettingsKey(keyCode, j);
    return;
  }
  // For finding faults: . and , jump to the next room of the dungeon and back. Only with HD2D_ROOMS=1.
  if (pressed && (keyCode == SDLK_PERIOD || keyCode == SDLK_COMMA) && getenv("HD2D_ROOMS")) {
    char title[96];
    Hd2dRooms_Step(keyCode == SDLK_PERIOD ? 1 : -1, title, sizeof(title));
    SDL_SetWindowTitle(g_window, title);
    return;
  }
  if (j != 0)
    HandleCommand(j, pressed);
}

static void OpenOneGamepad(int i) {
  if (SDL_IsGameController(i)) {
    SDL_GameController *controller = SDL_GameControllerOpen(i);
    if (controller) g_gamepad = controller;
    else
      fprintf(stderr, "Could not open gamepad %d: %s\n", i, SDL_GetError());
  }
}

static int RemapSdlButton(int button) {
  switch (button) {
  case SDL_CONTROLLER_BUTTON_A: return kGamepadBtn_A;
  case SDL_CONTROLLER_BUTTON_B: return kGamepadBtn_B;
  case SDL_CONTROLLER_BUTTON_X: return kGamepadBtn_X;
  case SDL_CONTROLLER_BUTTON_Y: return kGamepadBtn_Y;
  case SDL_CONTROLLER_BUTTON_BACK: return kGamepadBtn_Back;
  case SDL_CONTROLLER_BUTTON_GUIDE: return kGamepadBtn_Guide;
  case SDL_CONTROLLER_BUTTON_START: return kGamepadBtn_Start;
  case SDL_CONTROLLER_BUTTON_LEFTSTICK: return kGamepadBtn_L3;
  case SDL_CONTROLLER_BUTTON_RIGHTSTICK: return kGamepadBtn_R3;
  case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: return kGamepadBtn_L1;
  case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: return kGamepadBtn_R1;
  case SDL_CONTROLLER_BUTTON_DPAD_UP: return kGamepadBtn_DpadUp;
  case SDL_CONTROLLER_BUTTON_DPAD_DOWN: return kGamepadBtn_DpadDown;
  case SDL_CONTROLLER_BUTTON_DPAD_LEFT: return kGamepadBtn_DpadLeft;
  case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: return kGamepadBtn_DpadRight;
  default: return -1;
  }
}

static void HandleGamepadInput(int button, bool pressed) {
  if (!!(g_gamepad_modifiers & (1 << button)) == pressed)
    return;
  g_gamepad_modifiers ^= 1 << button;
  if (pressed)
    g_gamepad_last_cmd[button] = FindCmdForGamepadButton(button, g_gamepad_modifiers);
  if (pressed && Hd2dSettings_WantsButton()) {
    Hd2dSettings_Button(button);
    g_gamepad_last_cmd[button] = 0;
    return;
  }
  if (pressed && Hd2dSettings_Open()) {
    SettingsKey(0, g_gamepad_last_cmd[button]);
    return;
  }
  if (g_gamepad_last_cmd[button] != 0)
    HandleCommand(g_gamepad_last_cmd[button], pressed);
}

static void HandleVolumeAdjustment(int volume_adjustment) {
#if SYSTEM_VOLUME_MIXER_AVAILABLE
  int current_volume = GetApplicationVolume();
  int new_volume = IntMin(IntMax(0, current_volume + volume_adjustment * 5), 100);
  SetApplicationVolume(new_volume);
  printf("[System Volume]=%i\n", new_volume);
#else
  g_sdl_audio_mixer_volume = IntMin(IntMax(0, g_sdl_audio_mixer_volume + volume_adjustment * (SDL_MIX_MAXVOLUME >> 4)), SDL_MIX_MAXVOLUME);
  printf("[SDL mixer volume]=%i\n", g_sdl_audio_mixer_volume);
#endif
}

// Approximates atan2(y, x) normalized to the [0,4) range
// with a maximum error of 0.1620 degrees
// normalized_atan(x) ~ (b x + x^2) / (1 + 2 b x + x^2)
static float ApproximateAtan2(float y, float x) {
  uint32 sign_mask = 0x80000000;
  float b = 0.596227f;
  // Extract the sign bits
  uint32 ux_s = sign_mask & *(uint32 *)&x;
  uint32 uy_s = sign_mask & *(uint32 *)&y;
  // Determine the quadrant offset
  float q = (float)((~ux_s & uy_s) >> 29 | ux_s >> 30);
  // Calculate the arctangent in the first quadrant
  float bxy_a = b * x * y;
  if (bxy_a < 0.0f) bxy_a = -bxy_a;  // avoid fabs
  float num = bxy_a + y * y;
  float atan_1q = num / (x * x + bxy_a + num + 0.000001f);
  // Translate it to the proper quadrant
  uint32_t uatan_2q = (ux_s ^ uy_s) | *(uint32 *)&atan_1q;
  return q + *(float *)&uatan_2q;
}

static void HandleGamepadAxisInput(int gamepad_id, int axis, int value) {
  static int last_gamepad_id, last_x, last_y;
  if (axis == SDL_CONTROLLER_AXIS_LEFTX || axis == SDL_CONTROLLER_AXIS_LEFTY) {
    // ignore other gamepads unless they have a big input
    if (last_gamepad_id != gamepad_id) {
      if (value > -16000 && value < 16000)
        return;
      last_gamepad_id = gamepad_id;
      last_x = last_y = 0;
    }
    *(axis == SDL_CONTROLLER_AXIS_LEFTX ? &last_x : &last_y) = value;
    int buttons = 0;
    if (last_x * last_x + last_y * last_y >= 10000 * 10000) {
      // in the non deadzone part, divide the circle into eight 45 degree
      // segments rotated by 22.5 degrees that control which direction to move.
      // todo: do this without floats?
      static const uint8 kSegmentToButtons[8] = {
        1 << 4,           // 0 = up
        1 << 4 | 1 << 7,  // 1 = up, right
        1 << 7,           // 2 = right
        1 << 7 | 1 << 5,  // 3 = right, down
        1 << 5,           // 4 = down
        1 << 5 | 1 << 6,  // 5 = down, left
        1 << 6,           // 6 = left
        1 << 6 | 1 << 4,  // 7 = left, up
      };
      uint8 angle = (uint8)(int)(ApproximateAtan2(last_y, last_x) * 64.0f + 0.5f);
      buttons = kSegmentToButtons[(uint8)(angle + 16 + 64) >> 5];
    }
    g_gamepad_buttons = buttons;
  } else if ((axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT || axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT)) {
    if (value < 12000 || value >= 16000)  // hysteresis
      HandleGamepadInput(axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT ? kGamepadBtn_L2 : kGamepadBtn_R2, value >= 12000);
  }
}

static bool LoadRom(const char *filename) {
  size_t length = 0;
  uint8 *file = ReadWholeFile(filename, &length);
  if(!file) Die("Failed to read file");
  bool result = EmuInitialize(file, length);
  free(file);
  return result;
}

static bool ParseLinkGraphics(uint8 *file, size_t length) {
  if (length < 27 || memcmp(file, "ZSPR", 4) != 0)
    return false;
  uint32 pixel_offs = DWORD(file[9]);
  uint32 pixel_length = WORD(file[13]);
  uint32 palette_offs = DWORD(file[15]);
  uint32 palette_length = WORD(file[19]);
  if ((uint64)pixel_offs + pixel_length > length ||
      (uint64)palette_offs + palette_length > length ||
      pixel_length != 0x7000)
    return false;
  if (kPalette_ArmorAndGloves_SIZE != 150 || kLinkGraphics_SIZE != 0x7000)
    Die("ParseLinkGraphics: Invalid asset sizes");
  memcpy(kLinkGraphics, file + pixel_offs, 0x7000);
  if (palette_length >= 120)
    memcpy(kPalette_ArmorAndGloves, file + palette_offs, 120);
  if (palette_length >= 124)
    memcpy(kGlovesColor, file + palette_offs + 120, 4);
  return true;
}

static void LoadLinkGraphics() {
  if (g_config.link_graphics) {
    fprintf(stderr, "Loading Link Graphics: %s\n", g_config.link_graphics);
    size_t length = 0;
    uint8 *file = ReadWholeFile(g_config.link_graphics, &length);
    if (file == NULL || !ParseLinkGraphics(file, length))
      Die("Unable to load file");
    free(file);
  }
}


const uint8 *g_asset_ptrs[kNumberOfAssets];
uint32 g_asset_sizes[kNumberOfAssets];

// Has it been made for this version of the game?
static bool AssetsFit(void) {
  static const char kSig[] = { kAssets_Sig };
  char head[sizeof(kSig)];
  FILE *f = fopen("zelda3_assets.dat", "rb");
  const bool fits = f && fread(head, 1, sizeof(head), f) == sizeof(head) && !memcmp(head, kSig, sizeof(kSig));
  if (f) fclose(f);
  return fits;
}

static void LoadAssets() {
  size_t length = 0;
  uint8 *data = ReadWholeFile("zelda3_assets.dat", &length);
  if (!data) {
    size_t bps_length, bps_src_length;
    uint8 *bps, *bps_src;
    bps = ReadWholeFile("zelda3_assets.bps", &bps_length);
    if (!bps)
      Die("Failed to read zelda3_assets.dat. Please see the README for information about how you get this file.");
    bps_src = ReadWholeFile("zelda3.sfc", &bps_src_length);
    if (!bps_src)
      Die("Missing file: zelda3.sfc");
    data = ApplyBps(bps_src, bps_src_length, bps, bps_length, &length);
    if (!data)
      Die("Unable to apply zelda3_assets.bps. Please make sure you got the right version of 'zelda3.sfc'");
  }

  static const char kAssetsSig[] = { kAssets_Sig };

  if (length < 16 + 32 + 32 + 8 + kNumberOfAssets * 4 ||
      memcmp(data, kAssetsSig, 48) != 0 ||
      *(uint32*)(data + 80) != kNumberOfAssets)
    Die("Invalid assets file");

  uint32 offset = 88 + kNumberOfAssets * 4 + *(uint32 *)(data + 84);

  for (size_t i = 0; i < kNumberOfAssets; i++) {
    uint32 size = *(uint32 *)(data + 88 + i * 4);
    offset = (offset + 3) & ~3;
    if ((uint64)offset + size > length)
      Die("Assets file corruption");
    g_asset_sizes[i] = size;
    g_asset_ptrs[i] = data + offset;
    offset += size;
  }

  if (g_config.features0 & kFeatures0_DimFlashes) { // patch dungeon floor palettes
    kPalette_DungBgMain[0x484] = 0x70;
    kPalette_DungBgMain[0x485] = 0x95;
    kPalette_DungBgMain[0x486] = 0x57;
  }
}

// Everything the player has lies in this folder. The first time it gets the zelda3.ini that came with the program.
static bool UseFolder(const char *home, const char *inside) {
  char buf[4096];
  if (chdir(home) != 0) return false;
#if defined(_WIN32)
  _mkdir("saves"), _mkdir("msu");
#else
  mkdir("saves", 0755), mkdir("msu", 0755);
#endif
  FILE *to = fopen("zelda3.ini", "rb");
  if (!to) {
    snprintf(buf, sizeof(buf), "%szelda3.ini", inside);
    FILE *from = fopen(buf, "rb");
    if (from && (to = fopen("zelda3.ini", "wb")) != NULL)
      for (size_t n; (n = fread(buf, 1, sizeof(buf), from)) != 0;) fwrite(buf, 1, n, to);
    if (from) fclose(from);
  }
  if (to) fclose(to);
  return true;
}

// Go some steps up and find zelda3.ini
static void SwitchDirectory() {
  char buf[4096];
  const char *data = getenv("RECOMPLAUNCHER_DATA");  // started by RecompLauncher, which looks after this folder
  if (data && *data) {
    char *beside = SDL_GetBasePath();
    const bool good = beside && UseFolder(data, beside);
    SDL_free(beside);
    if (good) return;
    fprintf(stderr, "Cannot use %s\n", data);
  }
#ifdef __APPLE__
  // An app must not write into itself. Its files lie in the user's Library.
  char *inside = SDL_GetBasePath();
  if (inside && strstr(inside, ".app/Contents/")) {
    char *home = SDL_GetPrefPath("", "Zelda 3 HD-2D");
    if (home && UseFolder(home, inside)) {
      SDL_free(home), SDL_free(inside);
      return;
    }
    SDL_free(home);
  }
  SDL_free(inside);
#endif
  if (!getcwd(buf, sizeof(buf) - 32))
    return;
  size_t pos = strlen(buf);

  for (int step = 0; pos != 0 && step < 3; step++) {
    memcpy(buf + pos, "/zelda3.ini", 12);
    FILE *f = fopen(buf, "rb");
    if (f) {
      fclose(f);
      buf[pos] = 0;
      if (step != 0) {
        printf("Found zelda3.ini in %s\n", buf);
        int err = chdir(buf);
        (void)err;
      }
      return;
    }
    pos--;
    while (pos != 0 && buf[pos] != '/' && buf[pos] != '\\')
      pos--;
  }
  // Started with a double click: the files lie beside the program.
  char *base = SDL_GetBasePath();
  if (base) {
    int err = chdir(base);
    (void)err;
    SDL_free(base);
  }
}

MemBlk FindInAssetArray(int asset, int idx) {
  return FindIndexInMemblk((MemBlk) { g_asset_ptrs[asset], g_asset_sizes[asset] }, idx);
}
