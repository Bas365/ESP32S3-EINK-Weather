#include "forecast13.h"
#include "config13.h"
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>

static const char *HOURLY_VARS[] = {
    "temperature_2m", "apparent_temperature", "dew_point_2m", "relative_humidity_2m",
    "precipitation_probability", "rain", "pressure_msl", "wind_speed_10m",
    "wind_direction_10m", "wind_gusts_10m"};
static const int N_HOURLY = sizeof(HOURLY_VARS) / sizeof(HOURLY_VARS[0]);

static const char *DAILY_VARS[] = {
    "weather_code", "temperature_2m_max", "temperature_2m_min", "rain_sum",
    "precipitation_probability_max", "wind_speed_10m_max", "wind_gusts_10m_max",
    "wind_direction_10m_dominant", "sunrise", "sunset"};
static const int N_DAILY = sizeof(DAILY_VARS) / sizeof(DAILY_VARS[0]);

static String joinVars(const char **v, int n) {
  String s;
  for (int i = 0; i < n; ++i) {
    if (i) s += ",";
    s += v[i];
  }
  return s;
}

int fetchForecast(Forecast &fc, const char *lat, const char *lon) {
  String url = String("https://api.open-meteo.com/v1/forecast?latitude=") + lat +
               "&longitude=" + lon + "&hourly=" + joinVars(HOURLY_VARS, N_HOURLY) +
               "&daily=" + joinVars(DAILY_VARS, N_DAILY) +
               "&timezone=auto&forecast_days=" + String(FC_DAYS) +
               "&timeformat=unixtime&wind_speed_unit=kmh";

  WiFiClientSecure client;
  client.setInsecure();  // same as USE_HTTPS_NO_CERT_VERIF on the 7.5" build
  HTTPClient http;
  http.setConnectTimeout(HTTP_TIMEOUT_MS);
  http.setTimeout(HTTP_TIMEOUT_MS);
  http.useHTTP10(true);  // no chunked encoding, so we can stream-parse
  if (!http.begin(client, url)) return -1;
  int code = http.GET();
  Serial.printf("[forecast] HTTP %d\n", code);
  if (code != HTTP_CODE_OK) {
    http.end();
    return code;
  }

  JsonDocument filter;
  filter["utc_offset_seconds"] = true;
  filter["hourly"]["time"] = true;
  for (int i = 0; i < N_HOURLY; ++i) filter["hourly"][HOURLY_VARS[i]] = true;
  filter["daily"]["time"] = true;
  for (int i = 0; i < N_DAILY; ++i) filter["daily"][DAILY_VARS[i]] = true;

  JsonDocument doc;  // large allocations land in PSRAM on the S3 Plus
  DeserializationError err =
      deserializeJson(doc, http.getStream(), DeserializationOption::Filter(filter));
  http.end();
  if (err) {
    Serial.printf("[forecast] JSON error: %s\n", err.c_str());
    return -256 - (int)err.code();
  }

  fc.utcOffset = doc["utc_offset_seconds"] | 0;
  JsonObject H = doc["hourly"].as<JsonObject>();
  JsonArray ht = H["time"].as<JsonArray>();
  fc.nHours = min((int)ht.size(), FC_HOURS);
  fc.start = ht[0] | (time_t)0;
  JsonArray hv[N_HOURLY];
  for (int i = 0; i < N_HOURLY; ++i) hv[i] = H[HOURLY_VARS[i]].as<JsonArray>();
  for (int k = 0; k < fc.nHours; ++k) {
    FcHour &h = fc.h[k];
    h.T = hv[0][k] | 0.0f;
    h.feels = hv[1][k] | h.T;
    h.Td = hv[2][k] | h.T;
    h.rh = hv[3][k] | 0.0f;
    h.pop = hv[4][k] | 0.0f;
    h.mm = hv[5][k] | 0.0f;  // rain only (mm/h), not showers or snow
    h.pr = hv[6][k] | 1013.0f;
    h.spd = hv[7][k] | 0.0f;
    h.dir = hv[8][k] | 0.0f;
    h.gust = hv[9][k] | h.spd;
  }
  // pad if the API returned fewer hours than expected
  for (int k = fc.nHours; k < FC_HOURS; ++k) fc.h[k] = fc.h[max(0, fc.nHours - 1)];

  JsonObject D = doc["daily"].as<JsonObject>();
  JsonArray dt = D["time"].as<JsonArray>();
  JsonArray dv[N_DAILY];
  for (int i = 0; i < N_DAILY; ++i) dv[i] = D[DAILY_VARS[i]].as<JsonArray>();
  int nd = min((int)dt.size(), FC_DAYS);
  for (int k = 0; k < FC_DAYS; ++k) {
    int j = min(k, max(0, nd - 1));
    FcDay &d = fc.d[k];
    d.t = dt[j] | (time_t)0;
    d.code = dv[0][j] | 0;
    d.hi = dv[1][j] | 0.0f;
    d.lo = dv[2][j] | 0.0f;
    d.mm = dv[3][j] | 0.0f;  // rain_sum
    d.pop = dv[4][j] | 0.0f;
    d.spd = dv[5][j] | 0.0f;
    d.gust = dv[6][j] | 0.0f;
    d.dir = dv[7][j] | 0.0f;
    d.sunrise = dv[8][j] | (time_t)0;
    d.sunset = dv[9][j] | (time_t)0;
  }
  Serial.printf("[forecast] %d hours, %d days, start %ld\n", fc.nHours, nd, (long)fc.start);
  return fc.nHours > 0 ? 200 : -2;
}

int fetchStationCoords(const String &station, const String &apiKey, String &lat, String &lon) {
  String url = "https://api.weather.com/v2/pws/observations/current?stationId=" + station +
               "&format=json&units=m&apiKey=" + apiKey;
  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  http.setConnectTimeout(HTTP_TIMEOUT_MS);
  http.setTimeout(HTTP_TIMEOUT_MS);
  http.useHTTP10(true);
  if (!http.begin(client, url)) return -1;
  int code = http.GET();
  Serial.printf("[station] %s lookup: HTTP %d\n", station.c_str(), code);
  if (code != HTTP_CODE_OK) {
    http.end();
    return code;
  }
  JsonDocument filter;
  filter["observations"][0]["lat"] = true;
  filter["observations"][0]["lon"] = true;
  JsonDocument doc;
  DeserializationError err =
      deserializeJson(doc, http.getStream(), DeserializationOption::Filter(filter));
  http.end();
  if (err || doc["observations"][0]["lat"].isNull()) return -2;
  lat = String(doc["observations"][0]["lat"].as<double>(), 6);
  lon = String(doc["observations"][0]["lon"].as<double>(), 6);
  Serial.printf("[station] coordinates %s,%s\n", lat.c_str(), lon.c_str());
  return 200;
}

// Weather.com / WU icon code (0-47) -> nearest WMO code used by dayIcon()
static int wuIconToWmo(int ic) {
  switch (ic) {
    case 0: case 1: case 2: case 3: case 4: case 37: case 38: case 47: return 95;
    case 5: case 6: case 7: case 8: case 10: case 35: return 66;
    case 9: return 51;
    case 11: case 39: case 45: return 80;
    case 12: return 63;
    case 40: return 65;
    case 13: case 14: case 15: case 16: case 17: case 18: case 41: case 46: return 71;
    case 42: case 43: return 75;
    case 19: case 20: case 21: case 22: return 45;
    case 26: case 27: case 28: return 3;
    case 23: case 24: case 29: case 30: return 2;
    case 33: case 34: return 1;
    case 25: case 31: case 32: case 36: return 0;
    default: return -1;
  }
}

static int ymd(time_t t) {
  tm x;
  localtime_r(&t, &x);
  return (x.tm_year + 1900) * 10000 + (x.tm_mon + 1) * 100 + x.tm_mday;
}

int fetchWuDaily(Forecast &fc, const String &lat, const String &lon, const String &apiKey,
                 int *nDays) {
  if (nDays) *nDays = 0;
  if (apiKey.isEmpty()) return -4;
  String url = "https://api.weather.com/v3/wx/forecast/daily/5day?geocode=" + lat + "," + lon +
               "&format=json&units=m&language=en-US&apiKey=" + apiKey;
  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  http.setConnectTimeout(HTTP_TIMEOUT_MS);
  http.setTimeout(HTTP_TIMEOUT_MS);
  http.useHTTP10(true);
  if (!http.begin(client, url)) return -1;
  int code = http.GET();
  Serial.printf("[wu daily] HTTP %d\n", code);
  if (code != HTTP_CODE_OK) {
    http.end();
    return code;
  }
  JsonDocument filter;
  const char *dayKeys[] = {"validTimeUtc", "temperatureMax", "temperatureMin",
                           "calendarDayTemperatureMax", "qpfRain"};
  for (const char *k : dayKeys) filter[k] = true;
  const char *partKeys[] = {"iconCode", "precipChance", "windSpeed", "windDirection"};
  for (const char *k : partKeys) filter["daypart"][0][k] = true;
  JsonDocument doc;
  DeserializationError err =
      deserializeJson(doc, http.getStream(), DeserializationOption::Filter(filter));
  http.end();
  if (err) {
    Serial.printf("[wu daily] JSON error %s\n", err.c_str());
    return -2;
  }
  JsonArray vt = doc["validTimeUtc"].as<JsonArray>();
  JsonObject dp = doc["daypart"][0].as<JsonObject>();
  int replaced = 0;
  for (int j = 0; j < (int)vt.size(); ++j) {
    int date = ymd(vt[j].as<long>());
    int k = -1;
    for (int i = 0; i < FC_DAYS; ++i)
      if (ymd(fc.d[i].t + 12 * 3600) == date) k = i;
    if (k < 0) continue;  // e.g. yesterday, kept by WU until 3 am
    FcDay &d = fc.d[k];
    // High: temperatureMax goes null for today after 3 pm, then use the calendar-day max
    if (!doc["temperatureMax"][j].isNull()) d.hi = doc["temperatureMax"][j].as<float>();
    else if (!doc["calendarDayTemperatureMax"][j].isNull())
      d.hi = doc["calendarDayTemperatureMax"][j].as<float>();
    if (!doc["temperatureMin"][j].isNull()) d.lo = doc["temperatureMin"][j].as<float>();
    if (!doc["qpfRain"][j].isNull()) d.mm = doc["qpfRain"][j].as<float>();
    // Day part (2j) and night part (2j+1); the day part is null late in the day
    JsonVariant icD = dp["iconCode"][2 * j], icN = dp["iconCode"][2 * j + 1];
    int wmo = wuIconToWmo(!icD.isNull() ? icD.as<int>() : (icN.isNull() ? -1 : icN.as<int>()));
    if (wmo >= 0) d.code = wmo;
    float pop = -1, spd = -1, dir = d.dir;
    for (int p = 2 * j; p <= 2 * j + 1; ++p) {
      if (!dp["precipChance"][p].isNull()) pop = max(pop, dp["precipChance"][p].as<float>());
      if (!dp["windSpeed"][p].isNull() && dp["windSpeed"][p].as<float>() > spd) {
        spd = dp["windSpeed"][p].as<float>();
        if (!dp["windDirection"][p].isNull()) dir = dp["windDirection"][p].as<float>();
      }
    }
    if (pop >= 0) d.pop = pop;
    if (spd >= 0) {
      d.spd = spd;
      d.dir = dir;
    }
    ++replaced;
  }
  Serial.printf("[wu daily] %d day cards from Weather Underground\n", replaced);
  if (nDays) *nDays = replaced;
  return 200;
}
