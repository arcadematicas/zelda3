// Intro FMV MSU1 per le partite nuove (vedi hd_intro.c).
#ifndef ZELDA3_HD_INTRO_H_
#define ZELDA3_HD_INTRO_H_

#include "types.h"

// La prossima caricamento di una partita nuova deve riprodurre il video.
void HdIntro_RequestNewGame(void);
// Se c'e' una richiesta, la consuma e riproduce il video (se i file esistono).
void HdIntro_PlayIfPending(void);

#endif  // ZELDA3_HD_INTRO_H_
