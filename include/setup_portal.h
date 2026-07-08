/* WiFi/location setup portal for TRMNL OG Weather Station.
 *
 * Press KEY1 on the driver board (GPIO2) to start. The ESP32 creates an
 * open access point; connect a phone to it and a captive portal serves a
 * form for WiFi SSID/password, weather location (city, lat, lon) and the
 * Weather Underground station ID. Values are saved to NVS and override the
 * compiled-in secrets.h defaults on every subsequent boot.
 */

#ifndef SETUP_PORTAL_H
#define SETUP_PORTAL_H

#include <Arduino.h>

// Name of the WiFi network the device creates while in setup mode
#define SETUP_AP_SSID "Weather_EINK_Setup"

// Portal auto-exits (device restarts) after this long with no save
#define SETUP_PORTAL_TIMEOUT_MS (5UL * 60UL * 1000UL)

/* Run the setup portal. Blocks until either:
 *  - the user saves settings (device restarts, never returns), or
 *  - SETUP_PORTAL_TIMEOUT_MS elapses (returns false).
 */
bool runSetupPortal();

/* Persist lat/lon that were auto-resolved from the WU station ID (used by
 * main.cpp when the portal saved a location with blank coordinates).
 * Updates the active NVS config and the matching saved-location slot.
 */
void persistResolvedCoords(const String &lat, const String &lon);

#endif // SETUP_PORTAL_H
