#include "settings13.h"
#include "config13.h"
#include <Preferences.h>

#ifndef SECRET_WU_APIKEY
#define SECRET_WU_APIKEY ""
#endif

Settings13 cfg;

void loadSettings() {
  cfg.ssid = SECRET_WIFI_SSID;
  cfg.pass = SECRET_WIFI_PASSWORD;
  cfg.city = SECRET_CITY_STRING;
  cfg.lat = SECRET_LAT;
  cfg.lon = SECRET_LON;
  cfg.station = SECRET_STATION_ID;
  cfg.wuKey = SECRET_WU_APIKEY;
  Preferences p;
  if (!p.begin(CFG_NVS_NAMESPACE, true)) return;  // nothing saved yet
  cfg.ssid = p.getString("ssid", cfg.ssid);
  cfg.pass = p.getString("pass", cfg.pass);
  cfg.city = p.getString("city", cfg.city);
  cfg.lat = p.getString("lat", cfg.lat);
  cfg.lon = p.getString("lon", cfg.lon);
  cfg.station = p.getString("station", cfg.station);
  cfg.wuKey = p.getString("wukey", cfg.wuKey);
  p.end();
}

void saveResolvedCoords(const String &lat, const String &lon) {
  cfg.lat = lat;
  cfg.lon = lon;
  Preferences p;
  if (!p.begin(CFG_NVS_NAMESPACE, false)) return;
  p.putString("lat", lat);
  p.putString("lon", lon);
  p.end();
}
