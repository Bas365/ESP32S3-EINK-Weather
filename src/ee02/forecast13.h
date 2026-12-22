#pragma once
#include <Arduino.h>

#define FC_DAYS 10
#define FC_HOURS (FC_DAYS * 24)

struct FcHour {
  float T, feels, Td, rh, pop, mm, pr, spd, dir, gust;
};

struct FcDay {
  time_t t;  // local midnight (unix)
  int code;  // WMO weather code
  float hi, lo, mm, pop, spd, gust, dir;
  time_t sunrise, sunset;
};

struct Forecast {
  time_t start = 0;      // unix time of hourly[0] (local midnight today)
  int utcOffset = 0;     // seconds
  int nHours = 0;
  FcHour h[FC_HOURS];
  FcDay d[FC_DAYS];
};

// Fetches 10-day hourly + daily forecast from Open-Meteo (free, no key).
// Returns HTTP status (200 = OK) or a negative error code.
int fetchForecast(Forecast &fc, const char *lat, const char *lon);

// Looks up a Weather Underground station's coordinates (PWS v2 current
// observations). Returns HTTP status; on 200 sets lat/lon.
int fetchStationCoords(const String &station, const String &apiKey, String &lat, String &lon);
