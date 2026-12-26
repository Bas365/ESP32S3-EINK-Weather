/* Open-Meteo hourly forecast for the outlook graph (see open_meteo.h). */
#include "open_meteo.h"
#include "config.h"
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <time.h>

// Fail quickly: the graph has fallback data, and staying awake costs battery.
static const int OM_TIMEOUT_S = 4;
static const int OM_ATTEMPTS  = 2;

static DeserializationError deserializeOpenMeteo(Stream &json,
                                                 owm_hourly_t *hourly,
                                                 int count)
{
  JsonDocument filter;
  filter["hourly"]["time"]                      = true;
  filter["hourly"]["temperature_2m"]            = true;
  filter["hourly"]["precipitation_probability"] = true;

  JsonDocument doc;
  DeserializationError error = deserializeJson(doc, json,
                                               DeserializationOption::Filter(filter));
  if (error) return error;

  JsonArray times = doc["hourly"]["time"];
  JsonArray temp  = doc["hourly"]["temperature_2m"];
  JsonArray pop   = doc["hourly"]["precipitation_probability"];

  time_t now = time(nullptr);
  tm midnightTm = *localtime(&now);
  midnightTm.tm_hour  = 0;
  midnightTm.tm_min   = 0;
  midnightTm.tm_sec   = 0;
  midnightTm.tm_isdst = -1;
  const int64_t midnight = mktime(&midnightTm);

  int n = 0;
  const int total = times.size();
  for (int i = 0; i < total && n < count; ++i)
  {
    int64_t dt = times[i].as<int64_t>();
    if (dt < midnight || temp[i].isNull()) continue;
    owm_hourly_t &h = hourly[n++];
    h      = owm_hourly_t();
    h.dt   = dt;
    h.temp = temp[i].as<float>() + 273.15f;
    h.pop  = (pop[i] | 0.0f) / 100.0f;
  }
  if (n == 0) return DeserializationError::EmptyInput;

  for (; n < count; ++n)
  {
    hourly[n].dt = 0;
  }
  return error;
} // end deserializeOpenMeteo

int getOpenMeteoHourly(owm_hourly_t *hourly, int count)
{
  // timezone=auto starts the data at midnight at the location, which is not
  // this device's midnight if the two are in different time zones. The extra
  // day on each side covers that; earlier hours are skipped when parsing.
  String url = "https://api.open-meteo.com/v1/forecast?latitude=" + LAT
               + "&longitude=" + LON
               + "&hourly=temperature_2m,precipitation_probability"
                 "&timeformat=unixtime&timezone=auto"
                 "&past_days=1&forecast_days=3";

  Serial.println("Open-Meteo hourly forecast request");
  int status = 0;
  for (int attempt = 0; attempt < OM_ATTEMPTS; ++attempt)
  {
    if (WiFi.status() != WL_CONNECTED)
      return -512 - static_cast<int>(WiFi.status());

    WiFiClientSecure client;
    client.setInsecure();
    client.setHandshakeTimeout(OM_TIMEOUT_S); // default is 120s
    HTTPClient http;
    http.setConnectTimeout(OM_TIMEOUT_S * 1000);
    http.setTimeout(OM_TIMEOUT_S * 1000);
    http.useHTTP10(true); // no chunked encoding, so the stream is plain JSON
    if (!http.begin(client, url)) return -1;
    status = http.GET();
    if (status == HTTP_CODE_OK)
    {
      DeserializationError error =
          deserializeOpenMeteo(http.getStream(), hourly, count);
      if (error) status = -256 - static_cast<int>(error.code());
    }
    http.end();
    Serial.println("  " + String(status, DEC));
    if (status == HTTP_CODE_OK) break;
  }
  return status;
} // end getOpenMeteoHourly

const owm_hourly_t &hourlyAt(const owm_hourly_t *hourly, int count,
                             int64_t now)
{
  for (int i = 0; i < count && hourly[i].dt != 0; ++i)
  {
    if (hourly[i].dt <= now && now < hourly[i].dt + 3600) return hourly[i];
  }
  return hourly[0];
} // end hourlyAt
