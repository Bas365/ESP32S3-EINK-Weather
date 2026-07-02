/* API response deserialization for TWC APIs.
 *
 * Populates owm_resp_onecall_t (originally for OpenWeatherMap) from:
 *   - TWC Current Conditions v3 (geocode-based, no PWS required)
 *   - TWC Daily Forecast v3 (5-day forecast used for daily[] and hourly[])
 *
 * Mapping notes:
 *   weather.id   = TWC icon code (0-47)
 *   weather.icon = "d" (day) or "n" (night)
 *   Temperatures converted Celsius -> Kelvin (+273.15)
 *   Wind speeds converted km/h -> m/s (/3.6)
 */

#include <algorithm>
#include <cmath>
#include <ctime>
#include <vector>
#include <ArduinoJson.h>
#include "api_response.h"
#include "config.h"
#include "history.h"

/* Deserializes WU PWS Current Conditions v2 response into r.current.
 *
 * Fields not available from PWS (weather icon, sunrise/sunset, clouds,
 * visibility) are left at 0 — getWUonecall() patches these from the forecast.
 */
DeserializationError deserializeWUCurrent(WiFiClient &json,
                                          owm_resp_onecall_t &r)
{
  JsonDocument filter;
  JsonObject obsFilter = filter["observations"].add<JsonObject>();
  obsFilter["epoch"]         = true;
  obsFilter["lat"]           = true;
  obsFilter["lon"]           = true;
  obsFilter["humidity"]      = true;
  obsFilter["uv"]            = true;
  obsFilter["winddir"]       = true;
  obsFilter["metric"]["temp"]        = true;
  obsFilter["metric"]["heatIndex"]   = true;
  obsFilter["metric"]["windChill"]   = true;
  obsFilter["metric"]["dewpt"]       = true;
  obsFilter["metric"]["windSpeed"]   = true;
  obsFilter["metric"]["windGust"]    = true;
  obsFilter["metric"]["pressure"]    = true;
  obsFilter["metric"]["precipRate"]  = true;
  obsFilter["metric"]["precipTotal"] = true;

  JsonDocument doc;
  DeserializationError error = deserializeJson(doc, json,
                                               DeserializationOption::Filter(filter));
#if DEBUG_LEVEL >= 1
  Serial.println("[debug] WUCurrent doc.overflowed() : " + String(doc.overflowed()));
#endif
#if DEBUG_LEVEL >= 2
  serializeJsonPretty(doc, Serial);
#endif
  if (error) return error;

  JsonObject obs = doc["observations"][0];
  if (obs.isNull()) return error;

  r.lat = obs["lat"].as<float>();
  r.lon = obs["lon"].as<float>();

  r.current.dt         = obs["epoch"]  .as<int64_t>();
  r.current.humidity   = obs["humidity"].as<int>();
  r.current.uvi        = obs["uv"]     .as<float>();
  r.current.wind_deg   = obs["winddir"].as<int>();

  JsonObject m = obs["metric"];
  float tempC = m["temp"].as<float>();
  r.current.temp       = tempC + 273.15f;
  // Feels-like: heat index only applies in heat, wind chill in cold;
  // WU returns temp for whichever doesn't apply. Null-safe via | default.
  {
    float heatIx = m["heatIndex"] | tempC;
    float windCh = m["windChill"] | tempC;
    r.current.feels_like = ((tempC >= 21.f) ? heatIx : windCh) + 273.15f;
  }
  r.current.dew_point  = m["dewpt"]     .as<float>() + 273.15f;
  r.current.pressure   = static_cast<int>(m["pressure"].as<float>());
  r.current.wind_speed = m["windSpeed"] .as<float>() / 3.6f;
  r.current.wind_gust  = m["windGust"]  .as<float>() / 3.6f;
  r.current.rain_1h      = m["precipRate"].as<float>();
  r.current.precip_total = m["precipTotal"] | 0.0f; // today's rainfall, mm

  // clouds, visibility, sunrise, sunset, weather: patched by getWUonecall()

  return error;
} // end deserializeWUCurrent

/* Deserializes TWC Daily Forecast v3 (5-day) response into r.daily[] and
 * r.hourly[] (using daypart entries as 12-hourly buckets).
 *
 * Also fills r.current.sunrise and r.current.sunset from today's forecast.
 */
DeserializationError deserializeWUForecast(WiFiClient &json,
                                           owm_resp_onecall_t &r)
{
  // Filter to only fields we use
  JsonDocument filter;
  filter["temperatureMax"]         = true;
  filter["temperatureMin"]         = true;
  filter["qpf"]                    = true;
  filter["qpfSnow"]                = true;
  filter["moonPhaseDay"]           = true;
  filter["sunriseTimeUtc"]         = true;
  filter["sunsetTimeUtc"]          = true;
  filter["validTimeUtc"]           = true;
  JsonObject dpFilter = filter["daypart"].add<JsonObject>();
  dpFilter["cloudCover"]       = true;
  dpFilter["dayOrNight"]       = true;
  dpFilter["iconCode"]         = true;
  dpFilter["precipChance"]     = true;
  dpFilter["qpf"]              = true;
  dpFilter["relativeHumidity"] = true;
  dpFilter["temperature"]      = true;
  dpFilter["uvIndex"]          = true;
  dpFilter["windDirection"]    = true;
  dpFilter["windSpeed"]        = true;
  dpFilter["wxPhraseShort"]    = true;

  JsonDocument doc;
  DeserializationError error = deserializeJson(doc, json,
                                               DeserializationOption::Filter(filter));
#if DEBUG_LEVEL >= 1
  Serial.println("[debug] WUForecast doc.overflowed() : " + String(doc.overflowed()));
#endif
#if DEBUG_LEVEL >= 2
  serializeJsonPretty(doc, Serial);
#endif
  if (error) return error;

  // daypart[0] is a SINGLE OBJECT whose members are parallel arrays with
  // 2 entries per day (index 2*day = daytime, 2*day+1 = nighttime).
  // Today's daytime entries become null in the afternoon (~3pm local).
  JsonObject dp0 = doc["daypart"][0];
  JsonArray dpIcon   = dp0["iconCode"];
  JsonArray dpCloud  = dp0["cloudCover"];
  JsonArray dpPop    = dp0["precipChance"];
  JsonArray dpQpf    = dp0["qpf"];
  JsonArray dpRh     = dp0["relativeHumidity"];
  JsonArray dpTemp   = dp0["temperature"];
  JsonArray dpUv     = dp0["uvIndex"];
  JsonArray dpWdir   = dp0["windDirection"];
  JsonArray dpWspd   = dp0["windSpeed"];
  JsonArray dpDon    = dp0["dayOrNight"];
  JsonArray dpPhrase = dp0["wxPhraseShort"];

  // --- Fill daily[] from 5-day forecast entries ---
  int numDays = 0;
  JsonArray validTimeUtc   = doc["validTimeUtc"]  .as<JsonArray>();
  JsonArray sunriseUtc     = doc["sunriseTimeUtc"].as<JsonArray>();
  JsonArray sunsetUtc      = doc["sunsetTimeUtc"] .as<JsonArray>();
  JsonArray tempMax        = doc["temperatureMax"].as<JsonArray>();
  JsonArray tempMin        = doc["temperatureMin"].as<JsonArray>();
  JsonArray qpf            = doc["qpf"]           .as<JsonArray>();
  JsonArray qpfSnow        = doc["qpfSnow"]       .as<JsonArray>();
  JsonArray moonPhaseDay   = doc["moonPhaseDay"]  .as<JsonArray>();

  for (JsonVariant v : validTimeUtc)
  {
    if (numDays >= OWM_NUM_DAILY) break;

    owm_daily_t &d = r.daily[numDays];
    d.dt         = v.as<int64_t>();
    d.sunrise    = sunriseUtc[numDays].isNull()   ? 0 : sunriseUtc[numDays]  .as<int64_t>();
    d.sunset     = sunsetUtc[numDays] .isNull()   ? 0 : sunsetUtc[numDays]   .as<int64_t>();
    d.moonrise   = 0;
    d.moonset    = 0;
    d.moon_phase = moonPhaseDay[numDays].isNull() ? 0.f
                   : moonPhaseDay[numDays].as<float>() / 29.5f;

    float tmax = tempMax[numDays].isNull() ? 0.f : tempMax[numDays].as<float>();
    float tmin = tempMin[numDays].isNull() ? 0.f : tempMin[numDays].as<float>();
    d.temp.max   = tmax + 273.15f;
    d.temp.min   = tmin + 273.15f;
    d.temp.day   = (tmax + tmin) / 2.f + 273.15f;
    d.temp.morn  = d.temp.min;
    d.temp.eve   = d.temp.day;
    d.temp.night = d.temp.min;
    d.rain       = qpf[numDays]    .isNull() ? 0.f : qpf[numDays]    .as<float>();
    d.snow       = qpfSnow[numDays].isNull() ? 0.f : qpfSnow[numDays].as<float>();

    // Use the daytime daypart (index = numDays*2) for daily representative values
    int dpDay   = numDays * 2;     // daytime daypart index
    int dpNight = numDays * 2 + 1; // nighttime daypart index

    // Prefer daytime daypart; fall back to nighttime if daytime is null
    bool dayNull = dpIcon.isNull() || dpIcon[dpDay].isNull();
    int dpIdx = dayNull ? dpNight : dpDay;

    if (!dpIcon.isNull() && !dpIcon[dpIdx].isNull())
    {
      d.weather.id          = dpIcon[dpIdx].as<int>();
      d.weather.icon        = String(dayNull ? "n" : "d");
      d.weather.description = dpPhrase[dpIdx].isNull() ? String("")
                              : dpPhrase[dpIdx].as<String>();
      d.weather.main        = d.weather.description;
      d.clouds              = dpCloud[dpIdx] | 0;
      d.pop                 = (dpPop[dpIdx] | 0) / 100.f;
      d.humidity            = dpRh[dpIdx]   | 0;
      d.wind_speed          = (dpWspd[dpIdx] | 0.0f) / 3.6f;
      d.wind_deg            = dpWdir[dpIdx] | 0;
      d.uvi                 = dpUv[dpIdx]   | 0.0f;
    }
    else
    {
      // no daypart data at all — avoid garbage/tornado (id 0) icons
      d.weather.id   = 44; // N/A
      d.weather.icon = String("d");
    }

    d.dew_point  = 0.f;
    d.pressure   = 0;
    d.visibility = 0;
    d.wind_gust  = 0.f;

    ++numDays;
  }

  // Propagate today's sunrise/sunset to current (getWUonecall patches this)
  if (numDays > 0 && r.daily[0].sunrise != 0)
  {
    r.current.sunrise = r.daily[0].sunrise;
    r.current.sunset  = r.daily[0].sunset;
  }

  // --- Fallback hourly[]: daypart entries as 12-hourly buckets. ---
  // Overwritten with true per-hour data by deserializeWUHourly() when the
  // hourly endpoint is available for this API key.
  int numH = 0;
  if (!dpIcon.isNull())
  {
    int totalDp = dpIcon.size();
    for (int k = 0; k < totalDp && numH < OWM_NUM_HOURLY; ++k)
    {
      if (dpIcon[k].isNull()) continue; // today's expired daytime slot

      owm_hourly_t &h = r.hourly[numH];
      // Timestamps: daily validTimeUtc is 07:00 local (per TWC docs).
      // Day segment (7am-7pm) -> +6h = 13:00 (midpoint).
      // Night segment (7pm-7am) -> +17h = 24:00, so the outlook graph's
      // "next midnight" close lands exactly at hour 24.
      int dayIdx = k / 2;
      bool isNightPart = (k % 2) == 1;
      h.dt = (dayIdx < numDays ? r.daily[dayIdx].dt : 0)
             + (isNightPart ? 17 * 3600LL : 6 * 3600LL);

      h.temp         = (dpTemp[k] | 0.0f) + 273.15f;
      h.feels_like   = h.temp;
      h.clouds       = dpCloud[k] | 0;
      h.humidity     = dpRh[k]    | 0;
      h.wind_speed   = (dpWspd[k] | 0.0f) / 3.6f;
      h.wind_deg     = dpWdir[k]  | 0;
      h.pop          = (dpPop[k]  | 0) / 100.f;
      h.rain_1h      = dpQpf[k]   | 0.0f;
      h.uvi          = dpUv[k]    | 0.0f;
      h.weather.id   = dpIcon[k]  | 44;
      h.weather.icon = (!dpDon[k].isNull() && dpDon[k].as<String>() == "D")
                       ? "d" : "n";
      h.weather.description = dpPhrase[k].isNull() ? String("")
                              : dpPhrase[k].as<String>();
      h.weather.main = h.weather.description;

      h.dew_point  = 0.f;
      h.pressure   = 0;
      h.visibility = 0;
      h.wind_gust  = 0.f;
      h.snow_1h    = 0.f;

      ++numH;
    }
  }
  // invalidate unused slots so the renderer skips them
  for (; numH < OWM_NUM_HOURLY; ++numH)
  {
    r.hourly[numH].dt = 0;
  }

  return error;
} // end deserializeWUForecast

/* Deserializes TWC Hourly Forecast v3 (2-day, 48 entries) into r.hourly[].
 *
 * Response shape: parallel arrays at the top level, one entry per hour,
 * starting at the current hour. Overwrites the coarse daypart-based hourly
 * fallback written by deserializeWUForecast().
 */
DeserializationError deserializeWUHourly(WiFiClient &json,
                                         owm_resp_onecall_t &r)
{
  JsonDocument filter;
  filter["validTimeUtc"]         = true;
  filter["temperature"]          = true;
  filter["temperatureFeelsLike"] = true;
  filter["precipChance"]         = true;
  filter["qpf"]                  = true;
  filter["qpfSnow"]              = true;
  filter["iconCode"]             = true;
  filter["dayOrNight"]           = true;
  filter["windSpeed"]            = true;
  filter["windDirection"]        = true;
  filter["windGust"]             = true;
  filter["relativeHumidity"]     = true;
  filter["uvIndex"]              = true;
  filter["cloudCover"]           = true;
  filter["wxPhraseShort"]        = true;

  JsonDocument doc;
  DeserializationError error = deserializeJson(doc, json,
                                               DeserializationOption::Filter(filter));
#if DEBUG_LEVEL >= 1
  Serial.println("[debug] WUHourly doc.overflowed() : " + String(doc.overflowed()));
#endif
#if DEBUG_LEVEL >= 2
  serializeJsonPretty(doc, Serial);
#endif
  if (error) return error;

  JsonArray tUtc   = doc["validTimeUtc"];
  if (tUtc.isNull() || tUtc.size() == 0)
  {
    return DeserializationError::EmptyInput;
  }
  JsonArray temp   = doc["temperature"];
  JsonArray feels  = doc["temperatureFeelsLike"];
  JsonArray pop    = doc["precipChance"];
  JsonArray qpf    = doc["qpf"];
  JsonArray qpfSn  = doc["qpfSnow"];
  JsonArray icon   = doc["iconCode"];
  JsonArray don    = doc["dayOrNight"];
  JsonArray wspd   = doc["windSpeed"];
  JsonArray wdir   = doc["windDirection"];
  JsonArray wgust  = doc["windGust"];
  JsonArray rh     = doc["relativeHumidity"];
  JsonArray uv     = doc["uvIndex"];
  JsonArray cloud  = doc["cloudCover"];
  JsonArray phrase = doc["wxPhraseShort"];

  int n = 0;
  for (JsonVariant v : tUtc)
  {
    if (n >= OWM_NUM_HOURLY) break;

    owm_hourly_t &h = r.hourly[n];
    h.dt           = v.as<int64_t>();
    h.temp         = (temp[n]  | 0.0f) + 273.15f;
    h.feels_like   = feels[n].isNull() ? h.temp : feels[n].as<float>() + 273.15f;
    h.pop          = (pop[n]   | 0) / 100.f;
    h.rain_1h      = qpf[n]    | 0.0f;
    h.snow_1h      = qpfSn[n]  | 0.0f;
    h.wind_speed   = (wspd[n]  | 0.0f) / 3.6f;
    h.wind_gust    = (wgust[n] | 0.0f) / 3.6f;
    h.wind_deg     = wdir[n]   | 0;
    h.humidity     = rh[n]     | 0;
    h.uvi          = uv[n]     | 0.0f;
    h.clouds       = cloud[n]  | 0;
    h.weather.id   = icon[n]   | 44;
    h.weather.icon = (!don[n].isNull() && don[n].as<String>() == "D")
                     ? "d" : "n";
    h.weather.description = phrase[n].isNull() ? String("")
                            : phrase[n].as<String>();
    h.weather.main = h.weather.description;

    h.dew_point  = 0.f;
    h.pressure   = 0;
    h.visibility = 0;

    ++n;
  }
  // invalidate unused slots so the renderer skips them
  for (; n < OWM_NUM_HOURLY; ++n)
  {
    r.hourly[n].dt = 0;
  }

  return error;
} // end deserializeWUHourly

/* Deserializes WU PWS Hourly History v2 (today) and queues each hour's
 * average temperature into the history module (historyBackfill).
 *
 * This backfills graph hours the device slept through (BED_TIME..WAKE_TIME)
 * with actual station readings so the outlook graph is continuous from 00:00.
 * Does not modify r.
 */
DeserializationError deserializeWUHistory(WiFiClient &json,
                                          owm_resp_onecall_t &r)
{
  (void)r;

  JsonDocument filter;
  JsonObject obsFilter = filter["observations"].add<JsonObject>();
  obsFilter["epoch"]             = true;
  obsFilter["metric"]["tempAvg"] = true;

  JsonDocument doc;
  DeserializationError error = deserializeJson(doc, json,
                                               DeserializationOption::Filter(filter));
#if DEBUG_LEVEL >= 1
  Serial.println("[debug] WUHistory doc.overflowed() : " + String(doc.overflowed()));
#endif
  if (error) return error;

  time_t now = time(nullptr);
  tm nowLocal = *localtime(&now);

  for (JsonObject obs : doc["observations"].as<JsonArray>())
  {
    if (obs["epoch"].isNull() || obs["metric"]["tempAvg"].isNull()) continue;
    time_t ts = obs["epoch"].as<int64_t>();
    tm lt = *localtime(&ts);
    if (lt.tm_yday != nowLocal.tm_yday || lt.tm_year != nowLocal.tm_year)
      continue; // only today's hours
    historyBackfill(lt.tm_hour, obs["metric"]["tempAvg"].as<float>() + 273.15f);
  }

  return error;
} // end deserializeWUHistory
