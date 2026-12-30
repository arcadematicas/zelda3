#pragma once
#include <stdbool.h>
// Other looks for Link: every .zspr in the directory "figuren" beside the game can be chosen in the settings.
#ifdef __cplusplus
extern "C" {
#endif
bool LinkFigures_Fits(const char *path);  // is this a figure of Link?
void LinkFigures_Load(void);          // once, when the graphics of the game are there
int LinkFigures_Count(void);          // 1 with only the original
const char *LinkFigures_Name(int i);  // the file without its end, NULL for the original
int LinkFigures_Id(int i);            // stays the same when other files come and go, 0 for the original
int LinkFigures_Find(int id);         // 0 if it is not there any more
void LinkFigures_Use(int i);          // at once, also in the picture that is on the screen
void LinkFigures_Again(void);         // after a saved state: it has the colours of the figure it was saved with
int *LinkFigures_Chosen(void);        // the setting (an id) of the file that is played or pointed at, without one that for new files
void LinkFigures_Frame(void);         // after every frame of the game: each file has its own Link
int LinkFigures_FileTile(int file);   // where the page with the files finds the pieces of its Link
void LinkFigures_NewFile(int file);
void LinkFigures_CopyFile(int to, int from);
#ifdef __cplusplus
}
#endif
