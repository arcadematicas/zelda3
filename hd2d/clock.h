#pragma once
namespace hd2d {
struct DayLight {
  float tint[3], colour;   // every colour is multiplied by it, and how colourful the land still is
  float from[3], shadow;   // where the sun or the moon stands, and how strong its shadows are
  float evening;           // 1: lanterns and windows shine
  float sparkle;           // how much the snow glitters: most in the low light of the evening
};
DayLight ClockRun(float dt, bool story_night);
bool ClockOn();
int ClockMode();         // 0 always day, 1 a day takes an hour, 2 as late as it really is
void ClockSet(int mode);
void ClockSkip(float hours);
float ClockHour();
// How much of each season there is. All 0: there are none. Summer is the land as it was drawn.
struct Season { float spring, summer, autumn, winter; };
Season SeasonRun(float dt);  // once for every picture
int SeasonNow();             // 0 spring, 1 summer, 2 autumn, 3 winter, -1 none
enum { kSeason_None, kSeason_Spring, kSeason_Summer, kSeason_Autumn, kSeason_Winter, kSeason_Date, kSeason_Turns, kSeasonChoices };
extern const int kYearMinutes[8];
}
