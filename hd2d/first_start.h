#pragma once
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif
// The program comes without any game data. At the first start the player shows it his own ROM, and the data is made from that.
// False: he closed the window.
bool Hd2dFirstStart(void);
bool Hd2dFirstStart_Needed(void);
// The same without a window, for a launcher: --prepare --game=<ROM> --language=<ROM>. Prints "progress <0-1> <text>" lines, and
// "wrong-input <game or language> <why>". `ready`: the data is there and fits, then no ROM is needed. Returns the exit code.
int Hd2dFirstStart_Silent(int argc, char **argv, bool ready);
// Its SHA-1, without the header some files have in front. False: cannot be read. Something of another size gets an empty one. `sum`: 41 letters.
bool Hd2dRom_Sum(const char *path, char *sum);
// Runs prepare.py with it and waits. True: `file` is there now.
bool Hd2dRom_Make(const char *path, const char *file);
void Hd2dText(unsigned *pixels, int width, int x, int y, const char *text, unsigned ink);
int Hd2dTextWidth(const char *text);
#ifdef __cplusplus
}
#endif
