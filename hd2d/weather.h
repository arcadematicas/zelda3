#pragma once
// Showers that come and go by chance in spring, summer and autumn, see weather.cpp.
#ifdef __cplusplus
namespace hd2d {
struct Season;
struct Weather {
  float rain;    // how much falls: 0.3 a light one, 1 a heavy one
  float dark;    // how dark the clouds make the land
  float wind;    // 1: a storm, in autumn
  float flash;   // lightning, 0 to 1
  float wet;     // puddles: they grow while it rains and dry up afterwards
};
enum WeatherPlace { kWeather_Away, kWeather_Inside, kWeather_Outside, kWeather_Never, kWeather_Dark };  // no game, in a house or a cave, under the sky, where it never rains, in the dark world: only wind
Weather WeatherRun(float dt, WeatherPlace place, const Season &season);  // once for every picture
bool WeatherRains();
bool WeatherWinter();   // it snows then
void WeatherSwitch();   // a shower now, or the end of it
}
extern "C" {
#endif
typedef struct Hd2dWeatherSound { float rain, wind; int claps; float clap, far_off; } Hd2dWeatherSound;  // claps: counts them, how loud and how far the last one was
Hd2dWeatherSound Hd2dWeather_Sound(void);
#ifdef __cplusplus
}
#endif
