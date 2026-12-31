#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL.h>
#include "hd2d/first_start.h"
#include "hd2d/language.h"
#include "hd2d/settings.h"
#ifdef _WIN32
#include <windows.h>
#include <io.h>
#include <fcntl.h>
#define PREPARE "prepare\\prepare.exe"

// Like popen, but no black window opens for it.
static HANDLE g_child;
static FILE *Open(const char *what) {
  static char command[9000];
  snprintf(command, sizeof(command), "%s", what);
  SECURITY_ATTRIBUTES shared = { sizeof(shared), NULL, TRUE };
  HANDLE from, to;
  if (!CreatePipe(&from, &to, &shared, 0)) return NULL;
  SetHandleInformation(from, HANDLE_FLAG_INHERIT, 0);
  STARTUPINFOA start = { .cb = sizeof(start), .dwFlags = STARTF_USESTDHANDLES, .hStdOutput = to, .hStdError = to };
  PROCESS_INFORMATION child;
  const BOOL ok = CreateProcessA(NULL, command, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &start, &child);
  CloseHandle(to);
  if (!ok) { CloseHandle(from); return NULL; }
  CloseHandle(child.hThread), g_child = child.hProcess;
  return _fdopen(_open_osfhandle((intptr_t)from, _O_RDONLY | _O_TEXT), "r");
}
static int Close(FILE *f) {
  DWORD code = 1;
  fclose(f), WaitForSingleObject(g_child, INFINITE), GetExitCodeProcess(g_child, &code), CloseHandle(g_child);
  return (int)code;
}
#else
#define PREPARE "prepare/prepare"
#define Open(command) popen(command, "r")
#define Close pclose
#endif

static const char kData[] = "zelda3_assets.dat";
enum { kW = 320, kH = 180 };

static const char *T(const char *de, const char *en, const char *es) { return g_hd2d_prefs.german == 1 ? de : g_hd2d_prefs.german == 2 ? es : en; }

static bool Exists(const char *path) {
  FILE *f = fopen(path, "rb");
  if (f) fclose(f);
  return f != NULL;
}
bool Hd2dFirstStart_Needed(void) { return !Exists(kData); }

// SHA-1, to tell a wrong file at once instead of failing in the middle.
static void Sha1(const Uint8 *data, size_t size, char *hex) {
  Uint32 h[5] = { 0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476, 0xc3d2e1f0 };
  const size_t blocks = (size + 8) / 64 + 1;
  for (size_t b = 0; b < blocks; b++) {
    Uint32 w[80];
    for (int i = 0; i < 16; i++) {
      w[i] = 0;
      for (int k = 0; k < 4; k++) {
        const size_t at = b * 64 + i * 4 + k;
        w[i] = w[i] << 8 | (at < size ? data[at] : at == size ? 0x80 : at >= blocks * 64 - 8 ? (Uint8)((Uint64)size * 8 >> (blocks * 64 - 1 - at) * 8) : 0);
      }
    }
    for (int i = 16; i < 80; i++) { const Uint32 v = w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16]; w[i] = v << 1 | v >> 31; }
    Uint32 a = h[0], c1 = h[1], c = h[2], d = h[3], e = h[4];
    for (int i = 0; i < 80; i++) {
      const Uint32 f = i < 20 ? (c1 & c) | (~c1 & d) : i < 40 ? c1 ^ c ^ d : i < 60 ? (c1 & c) | (c1 & d) | (c & d) : c1 ^ c ^ d;
      const Uint32 t = (a << 5 | a >> 27) + f + e + w[i] + (i < 20 ? 0x5a827999 : i < 40 ? 0x6ed9eba1 : i < 60 ? 0x8f1bbcdc : 0xca62c1d6);
      e = d, d = c, c = c1 << 30 | c1 >> 2, c1 = a, a = t;
    }
    h[0] += a, h[1] += c1, h[2] += c, h[3] += d, h[4] += e;
  }
  sprintf(hex, "%08X%08X%08X%08X%08X", h[0], h[1], h[2], h[3], h[4]);
}

bool Hd2dRom_Sum(const char *path, char *sum) {
  sum[0] = 0;
  FILE *f = fopen(path, "rb");
  if (!f) return false;
  fseek(f, 0, SEEK_END);
  const long size = ftell(f);
  if (size < 0x100000 || size > 0x400200) { fclose(f); return true; }  // translations can be larger than the original
  Uint8 *data = malloc(size);
  fseek(f, 0, SEEK_SET);
  const bool ok = data && fread(data, 1, size, f) == (size_t)size;
  fclose(f);
  const long head = (size & 0xfffff) == 0x200 ? 0x200 : 0;  // some files have a header in front
  if (ok) Sha1(data + head, size - head, sum);
  free(data);
  return ok;
}

// A path as one word for the shell.
static void Quote(char *to, size_t size, const char *path) {
  size_t n = 0;
#ifdef _WIN32
  if (strchr(path, '"')) path = "";  // no file can be called that
  snprintf(to, size, "\"%s\"", path);
  (void)n;
#else
  to[n++] = '\'';
  for (; *path && n + 6 < size; path++) {
    if (*path == '\'') memcpy(to + n, "'\\''", 4), n += 4;
    else to[n++] = *path;
  }
  to[n++] = '\'', to[n] = 0;
#endif
}

static char g_choice[2048];
static SDL_atomic_t g_busy, g_result;

static int Choose(void *unused) {
  g_choice[0] = 0;
#if defined(__APPLE__)
  const char *command = "osascript -e 'POSIX path of (choose file with prompt \"Zelda: A Link to the Past (USA), .sfc / .smc\")' 2>/dev/null";
#elif defined(_WIN32)
  const char *command = "powershell -NoProfile -STA -Command \"Add-Type -AssemblyName System.Windows.Forms; [Console]::OutputEncoding=[Text.Encoding]::UTF8; $d=New-Object System.Windows.Forms.OpenFileDialog; $d.Filter='SNES ROM|*.sfc;*.smc|*.*|*.*'; if($d.ShowDialog() -eq 'OK'){$d.FileName}\"";
#else
  const char *command = "zenity --file-selection --title='Zelda: A Link to the Past (USA)' 2>/dev/null || kdialog --getopenfilename 2>/dev/null";
#endif
  FILE *p = Open(command);
  if (p) {
    if (!fgets(g_choice, sizeof(g_choice), p)) g_choice[0] = 0;
    Close(p);
    g_choice[strcspn(g_choice, "\r\n")] = 0;
  }
  SDL_AtomicSet(&g_busy, 0);
  return 0;
}

// Makes the data. In a finished package there is a program for it, else Python does it.
static char g_last[200];
bool Hd2dRom_Make(const char *path, const char *file) {
  char quoted[4096], own[2048] = "", program[4096], command[9000], line[512];
  Quote(quoted, sizeof(quoted), path);
  char *base = SDL_GetBasePath();  // beside the game, or inside the app of a Mac
  if (base) snprintf(own, sizeof(own), "%.*s" PREPARE, (int)(sizeof(own) - sizeof(PREPARE)), base), SDL_free(base);
  Quote(program, sizeof(program), own);
#ifdef _WIN32
  if (Exists(own)) snprintf(command, sizeof(command), "%s %s", program, quoted);
  else snprintf(command, sizeof(command), "python hd2d\\prepare.py %s", quoted);
#else
  if (Exists(own)) snprintf(command, sizeof(command), "%s %s 2>&1", program, quoted);
  else snprintf(command, sizeof(command), "PATH=\"$PATH:/opt/homebrew/bin:/usr/local/bin\" python3 hd2d/prepare.py %s 2>&1", quoted);
#endif
  g_last[0] = 0;
  FILE *p = Open(command), *log = fopen("first_start.log", "w");
  int code = 1;
  if (p) {
    while (fgets(line, sizeof(line), p)) {
      if (log) fputs(line, log);
      line[strcspn(line, "\r\n")] = 0;
      if (line[0]) snprintf(g_last, sizeof(g_last), "%.*s", (int)sizeof(g_last) - 1, line);  // only its beginning is shown
    }
    code = Close(p);
  }
  if (log) fclose(log);
  return code == 0 && Exists(file);
}
static const char *g_file;  // what comes out of it
static int Make(void *path) {
  SDL_AtomicSet(&g_result, Hd2dRom_Make(path, g_file) ? 1 : 2);
  SDL_AtomicSet(&g_busy, 0);
  return 0;
}

int Hd2dFirstStart_Silent(int argc, char **argv, bool ready) {
  const char *game = NULL, *other = NULL;
  char file[64];
  int language = 0;
  for (int i = 0; i < argc; i++) {
    if (!strncmp(argv[i], "--game=", 7)) game = argv[i] + 7;
    else if (!strncmp(argv[i], "--language=", 11)) other = argv[i] + 11;
    else { printf("Unknown: %s\n", argv[i]); return 2; }
  }
  if (game && *game) {
    const int what = Hd2dLanguage_OfRom(game);
    if (what != kLanguage_Usa) {
      printf("wrong-input game %s\n", what == kLanguage_Unreadable ? "This file cannot be read." : "This is not the USA version of A Link to the Past. Choose the unchanged USA ROM (.sfc or .smc).");
      return 1;
    }
  } else game = NULL;
  if (other && *other) {
    language = Hd2dLanguage_OfRom(other);
    if (language <= 0) {
      printf("wrong-input language %s\n", language == kLanguage_Usa ? "This is the USA version, its English texts are in the game already. Choose one in another language or none." :
             language == kLanguage_Unreadable ? "This file cannot be read." : "The game does not know this version. Choose another one or none.");
      return 1;
    }
    Hd2dLanguage_File(language, file, sizeof(file));
    if (Exists(file)) language = 0;  // added before
  }
  if (ready && !language) { printf("progress 1 Already built\n"); return 0; }
  if (!ready) {
    if (!game) { printf("The USA ROM of A Link to the Past is needed to set up the game.\n"); return 1; }
    printf("progress 0.05 Reading graphics, maps and sound\n"), fflush(stdout);
    if (!Hd2dRom_Make(game, kData)) { printf("The game could not be set up. The last message was: %s\n", g_last); return 1; }
  }
  if (language) {
    printf("progress 0.8 Adding the language: %s\n", Hd2dLanguage_Name(language)), fflush(stdout);
    if (!Hd2dRom_Make(other, file)) { printf("The language could not be added. The last message was: %s\n", g_last); return 1; }
    Hd2dLanguage_Choose(language);
  }
  printf("progress 1 Ready\n");
  return 0;
}

static void Center(unsigned *px, int y, const char *text, unsigned ink) {
  Hd2dText(px, kW, (kW - (int)strlen(text) * 6) / 2, y, text, ink);
}

bool Hd2dFirstStart(void) {
  static unsigned px[kW * kH];
  static char path[2048], other[2048], file[64];  // other: a ROM in another language, for its texts
  if (SDL_Init(SDL_INIT_VIDEO) != 0) { fprintf(stderr, "%s is missing. Make it with: python3 hd2d/prepare.py <your ROM>\n", kData); return false; }
  SDL_Window *window = SDL_CreateWindow("Zelda 3 HD-2D", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, kW * 3, kH * 3, SDL_WINDOW_ALLOW_HIGHDPI);
  SDL_Renderer *renderer = window ? SDL_CreateRenderer(window, -1, 0) : NULL;
  if (!renderer) { fprintf(stderr, "%s\n", SDL_GetError()); return false; }
  SDL_Texture *texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, kW, kH);
  SDL_RenderSetLogicalSize(renderer, kW, kH);
  enum { kAsk, kChoosing, kMaking } state = kAsk;
  bool usa = false;  // the game is there, now it is about a language
  int language = 0;
  const char *trouble = NULL;
  bool done = false, closed = false;
  const char *script = getenv("FIRST_START_ROM");  // for checks: as if it had been dropped here
  const char *script2 = getenv("FIRST_START_LANGUAGE");
  const char *shot = getenv("FIRST_START_SHOT");
  for (int frame = 0; !done && !closed; frame++) {
    SDL_Event e;
    bool open = false, got = false;
    while (SDL_PollEvent(&e)) {
      if (e.type == SDL_QUIT) closed = true;
      if (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_ESCAPE) usa ? (open = true) : (closed = true);
      if ((e.type == SDL_KEYDOWN && (e.key.keysym.sym == SDLK_RETURN || e.key.keysym.sym == SDLK_SPACE)) || e.type == SDL_MOUSEBUTTONUP) open = true;
      if (e.type == SDL_DROPFILE) {
        const int what = Hd2dLanguage_OfRom(e.drop.file);
        if (state == kAsk || (!usa && what > 0)) {  // maybe several at once
          if (what > 0) snprintf(other, sizeof(other), "%s", e.drop.file), language = what, trouble = NULL;
          else if (!usa) snprintf(path, sizeof(path), "%s", e.drop.file), got = true;
          else trouble = what == kLanguage_Usa ? T("DIE USA-FASSUNG IST SCHON DA.", "THE USA VERSION IS THERE ALREADY.", "THE USA VERSION IS THERE ALREADY.") : T("DIESE DATEI KENNT DAS SPIEL NICHT.", "THE GAME DOES NOT KNOW THIS FILE.", "THE GAME DOES NOT KNOW THIS FILE.");
        }
        SDL_free(e.drop.file);
      }
    }
    if (script2 && frame == 3) snprintf(other, sizeof(other), "%s", script2), language = Hd2dLanguage_OfRom(other);
    if (script && frame == 5) snprintf(path, sizeof(path), "%s", script), got = true;
    if (usa && state == kAsk && !other[0] && (open || (script && !shot))) { done = true; break; }  // to the game
    if (state == kAsk && open && !got && !usa) {
      SDL_AtomicSet(&g_busy, 1), state = kChoosing;
      SDL_DetachThread(SDL_CreateThread(Choose, "choose", NULL));
    } else if (state == kChoosing && !SDL_AtomicGet(&g_busy)) {
      state = kAsk;
      const int what = g_choice[0] ? Hd2dLanguage_OfRom(g_choice) : 0;
      if (what > 0) snprintf(other, sizeof(other), "%s", g_choice), language = what, trouble = NULL;
      else if (g_choice[0]) snprintf(path, sizeof(path), "%s", g_choice), got = true;
    } else if (state == kMaking && !SDL_AtomicGet(&g_busy)) {
      state = kAsk;
      const bool good = SDL_AtomicGet(&g_result) == 1;
      if (good && !usa) usa = true, trouble = NULL;
      else if (good) { Hd2dLanguage_Choose(language), done = true; break; }
      if (usa && !good) other[0] = 0;
      if (!good) trouble = T("DAS HAT NICHT GEKLAPPT. SIEHE FIRST_START.LOG", "THAT DID NOT WORK. SEE FIRST_START.LOG", "THAT DID NOT WORK. SEE FIRST_START.LOG");
    }
    if (got) {
      const int kind = Hd2dLanguage_OfRom(path);
      trouble = kind == kLanguage_Unreadable ? T("DIE DATEI L[SST SICH NICHT LESEN.", "THE FILE CANNOT BE READ.", "THE FILE CANNOT BE READ.") : kind != kLanguage_Usa ? T("DAS IST NICHT DIE USA-FASSUNG DES SPIELS.", "THIS IS NOT THE USA VERSION OF THE GAME.", "THIS IS NOT THE USA VERSION OF THE GAME.") : NULL;
      if (kind == kLanguage_Usa) {
        SDL_AtomicSet(&g_busy, 1), SDL_AtomicSet(&g_result, 0), state = kMaking, g_file = kData;
        SDL_DetachThread(SDL_CreateThread(Make, "make", path));
      }
    }
    if (usa && other[0] && state == kAsk) {
      Hd2dLanguage_File(language, file, sizeof(file));
      SDL_AtomicSet(&g_busy, 1), SDL_AtomicSet(&g_result, 0), state = kMaking, g_file = file;
      SDL_DetachThread(SDL_CreateThread(Make, "make", other));
    }
    const unsigned gold = 0xffd8a830, white = 0xfff8f8f8, grey = 0xffa8a8b8, red = 0xfff87060;
    for (int y = 0; y < kH; y++)
      for (int x = 0; x < kW; x++) {
        const bool rim = (x == 6 || x == kW - 7) ? y >= 6 && y < kH - 6 : (y == 6 || y == kH - 7) && x >= 6 && x < kW - 6;
        const bool drop = state == kAsk && ((y == 78 || y == 122) ? x >= 60 && x < 260 && (x + frame / 6) % 8 < 5 : (x == 60 || x == 259) && y >= 78 && y <= 122 && (y + frame / 6) % 8 < 5);
        px[y * kW + x] = rim || drop ? gold : 0xff101018 + (unsigned)(y / 12);
      }
    for (int k = 0; k < 3; k++)  // the three golden pieces
      for (int y = 0; y < 14; y++)
        for (int x = -y / 2; x <= y / 2; x++) px[(20 + (k > 0) * 15 + y) * kW + kW / 2 + (k == 0 ? 0 : k == 1 ? -8 : 8) + x] = y > 11 ? 0xffb88820 : 0xfff8d850;
    if (state == kMaking) {
      Center(px, 70, usa ? T("DIE SPRACHE WIRD HINZUGEF]GT.", "THE LANGUAGE IS BEING ADDED.", "THE LANGUAGE IS BEING ADDED.") : T("DEIN SPIEL WIRD VORBEREITET.", "YOUR GAME IS BEING PREPARED.", "TU JUEGO SE ESTA PREPARANDO."), white);
      Center(px, 82, T("DAS PASSIERT NUR BEIM ERSTEN MAL.", "THIS HAPPENS ONLY ONCE.", "ESTO PASA SOLO LA PRIMERA VEZ."), grey);
      for (int y = 104; y < 110; y++)
        for (int x = 80; x < 240; x++) px[y * kW + x] = (x - 80 + 160 - frame * 2 % 160) % 160 < 40 ? gold : 0xff302818;
    } else if (usa) {
      Center(px, 58, T("DAS SPIEL IST BEREIT. ANDERE SPRACHE?", "THE GAME IS READY. ANOTHER LANGUAGE?", "EL JUEGO ESTA LISTO. OTRO IDIOMA?"), white);
      Center(px, 67, T("DANN BRAUCHT ES AUCH DIE FASSUNG DIESER SPRACHE.", "THEN IT ALSO NEEDS THE VERSION IN THAT LANGUAGE.", "ENTONCES NECESITA LA VERSION EN ESE IDIOMA."), grey);
      Center(px, 97, T("ZIEH SIE HIERHER", "DROP IT HERE", "SUELTALA AQUI"), 0xfff8e080);
      if (trouble) Center(px, 134, trouble, red);
      Center(px, 146, T("ENTER ODER KLICK: SPIELEN", "ENTER OR CLICK: PLAY", "ENTER O CLIC: JUGAR"), 0xfff8e080);
      Center(px, 158, T("DAS GEHT AUCH SP[TER, IM LAUFENDEN SPIEL.", "THIS ALSO WORKS LATER, WHILE YOU PLAY.", "TAMBIEN VALE LUEGO, DURANTE LA PARTIDA."), 0xff808090);
    } else {
      if (other[0]) {
        char text[80];
        snprintf(text, sizeof(text), T("%s ERKANNT. ES FEHLT NOCH DIE USA-FASSUNG.", "%s FOUND. THE USA VERSION IS STILL MISSING.", "%s DETECTADO. FALTA LA VERSION DE USA."), Hd2dLanguage_Name(language));
        Center(px, 134, text, 0xff80f080);
      }
      Center(px, 58, T("ZUM SPIELEN BRAUCHST DU DEINE EIGENE SPIELDATEI:", "TO PLAY YOU NEED YOUR OWN COPY OF THE GAME:", "PARA JUGAR NECESITAS TU COPIA DEL JUEGO:"), white);
      Center(px, 67, "ZELDA: A LINK TO THE PAST (USA), .SFC / .SMC", grey);
      Center(px, 91, T("ZIEH DIE DATEI HIERHER", "DROP THE FILE HERE", "SUELTA EL ARCHIVO AQUI"), 0xfff8e080);
      Center(px, 103, T("ODER KLICK ZUM AUSW[HLEN", "OR CLICK TO CHOOSE IT", "O HAZ CLIC PARA ELEGIRLO"), grey);
      if (trouble) Center(px, 144, trouble, red);
      Center(px, 156, T("ES WIRD NICHTS HOCHGELADEN. ALLES BLEIBT HIER.", "NOTHING IS UPLOADED. EVERYTHING STAYS HERE.", "NADA SE SUBE. TODO SE QUEDA AQUI."), 0xff808090);
    }
    SDL_UpdateTexture(texture, NULL, px, kW * 4);
    SDL_RenderClear(renderer), SDL_RenderCopy(renderer, texture, NULL, NULL), SDL_RenderPresent(renderer);
    if (shot && (usa ? state == kAsk : frame == 40)) {
      FILE *f = fopen(shot, "wb");
      fprintf(f, "P6 %d %d 255\n", kW, kH);
      for (int i = 0; i < kW * kH; i++) fputc(px[i] >> 16 & 255, f), fputc(px[i] >> 8 & 255, f), fputc(px[i] & 255, f);
      fclose(f);
      if (!script || trouble || usa) closed = true;
    }
    SDL_Delay(16);
  }
  SDL_DestroyTexture(texture), SDL_DestroyRenderer(renderer), SDL_DestroyWindow(window);
  return done;
}
