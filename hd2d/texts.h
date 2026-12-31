#pragma once
#ifdef __cplusplus
extern "C" {
#endif
// The languages of the menu. The numbers are kept in the settings of the player: add new ones only at the end.
enum { kMenu_En, kMenu_De, kMenu_Fr, kMenu_Es, kMenu_It, kMenu_Pt, kMenu_Nl, kMenu_Pl, kMenu_Ru, kMenu_Ja, kMenu_Ko, kMenu_Zh, kMenu_Count };
const char *Hd2dMenu_Name(int language);            // as its speakers write it
int Hd2dMenu_OfLocale(const char *code);            // "de", "fr" ...; English for the unknown ones
// The text in the chosen language. German and English stand where they are used, the others are found by the English one.
const char *Hd2d_T(const char *de, const char *en);
#ifdef __cplusplus
}
#endif
