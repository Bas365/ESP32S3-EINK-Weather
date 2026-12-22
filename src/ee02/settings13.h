/* Runtime settings for the 13.3" build.
 *
 * Defaults come from include/secrets.h. The setup portal (side buttons) saves
 * overrides to NVS, which win on every later boot.
 */
#pragma once
#include <Arduino.h>

struct Settings13 {
  String ssid, pass;
  String city, lat, lon;  // lat/lon may be blank: resolved from the station
  String station;         // Weather Underground station ID (shown, used for coords)
  String wuKey;           // Weather Underground API key (used for coords lookup)
};

extern Settings13 cfg;

#define CFG_NVS_NAMESPACE "eink13"

void loadSettings();                                       // NVS over secrets.h
void saveResolvedCoords(const String &lat, const String &lon);
