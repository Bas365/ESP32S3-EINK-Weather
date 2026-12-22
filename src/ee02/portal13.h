/* Setup portal (same idea as the 7.5" build's setup mode).
 *
 * Press any of the three side buttons (or hold one while pressing RESET) to start.
 * The board creates an open Wi-Fi network SETUP_AP_SSID; join it from a
 * phone and a setup page opens (or browse to http://192.168.4.1). It sets
 * Wi-Fi, location, Weather Underground station ID and API key. Saving
 * stores them in NVS and restarts; they override secrets.h from then on.
 */
#pragma once
#include <Arduino.h>

#define SETUP_AP_SSID "Weather_EINK_Setup"
#define SETUP_PORTAL_TIMEOUT_MS (5UL * 60UL * 1000UL)

// Blocks until saved (restarts, never returns) or timed out (returns false).
bool runSetupPortal();

// Copy resolved lat/lon into the matching saved-location slot.
void portalRememberCoords(const String &lat, const String &lon);
