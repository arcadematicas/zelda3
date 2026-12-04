#ifndef ZELDA3_HUD_IT_H_
#define ZELDA3_HUD_IT_H_

#include "types.h"

// Menu Start in italiano (lingua dei dialoghi "it"): le scritte si disegnano
// con caratteri piu' stretti di quelli del gioco in caselle del BG3 libere
// mentre il menu e' aperto (quelle del testo dei dialoghi)
bool HudIt_Active(void);
// Spanish dialogue language ("es"): the options menu, the modern item menu
// and the button hints in Spanish
bool HudEs_Active(void);
// The game's own graphics translated (life, maps, Start menu): Italian or
// Spanish
bool HudIt_MenuActive(void);

// Intestazioni dei riquadri
enum {
  kHudItLabel_Item,       // "STRUMENTO" (ITEM)
  kHudItLabel_Do,         // "AZIONE" (DO)
  kHudItLabel_Equipment,  // "EQUIPAGGIAMENTO" (EQUIPMENT)
  kHudItLabel_Dungeon,    // "LABIRINTO" (DUNGEON ITEM)
  kHudItLabel_Pendants,   // "AMULETI" (PENDANTS)
  kHudItLabel_Crystals,   // "CRISTALLI" (CRYSTALS)
};
// Scrive l'intestazione a partire da dst (n caselle)
void HudIt_DrawLabel(uint16 *dst, int label);
// Lettera del carattere piccolo delle intestazioni (5 righe, '#' acceso;
// solo maiuscole, punto, apostrofo e spazio), NULL se manca
const char *const *HudIt_SmallGlyph(char c);
// Letter of the narrow font of the item names (6 rows, '#' lit; capitals,
// apostrophe, full stop, exclamation mark, space, 1-3), NULL if missing
const char *const *HudIt_NarrowGlyph(char c);

// Abilita' del riquadro AZIONE (0 ALZA, 1 LEGGI, 2 PARLA, 3 TIRA, 4 CORRI,
// 5 NUOTA) nella riga di 5 caselle dst; level e' il livello di ALZA (1-3);
// wide: lettere larghe del gioco (le colonne devono essere staccate)
void HudIt_DrawAbility(uint16 *dst, int ability, int level, bool wide);

// Nome dell'oggetto selezionato nel riquadro 8x2 (dst = prima casella in alto
// a sinistra, righe da 32 caselle)
void HudIt_DrawItemName(uint16 *dst, int item, int btn_index);
// Italian name of an item, with '\n' where the classic box breaks the line
const char *HudIt_ItemNameFor(int item);

typedef struct Ppu Ppu;
// "VITA" al posto di "LIFE" nell'HUD, "MAPPA" e "LIVELLO" al posto di "MAP"
// e "LEVEL" nella mappa dei labirinti, solo mentre la PPU disegna il fotogramma
void HudIt_BeforeRender(Ppu *ppu);
void HudIt_AfterRender(Ppu *ppu);
// The letters of the weathervane in the dialogue language: the 8x8 tile to
// use, not flipped, for quadrant q of a map16 block with these four map8
// entries (the tile graphics at chr_base), or NULL to use the game's tile
const uint16 *HudIt_AreaChr(const Ppu *ppu, int chr_base, const uint16 *entries, int q);

#endif  // ZELDA3_HUD_IT_H_
