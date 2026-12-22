#pragma once
#include "canvas6.h"
#include "forecast13.h"
#include <time.h>

struct StatusInfo {
  String city, station, date, updated;
  int rssi;           // 0 = no wifi
  int batteryPct;     // -1 = no battery (USB power)
};

// Layout A ("Wunderground stack"): status bar, 10 day cards, then hourly
// temperature / rain / wind / humidity+pressure graphs on one time axis.
void drawLayoutA(Canvas6 &c, const Forecast &fc, const StatusInfo &st, time_t now);

// Full-screen message (e.g. Wi-Fi or API failure), keeps the status bar.
void drawMessage(Canvas6 &c, const StatusInfo &st, const String &l1, const String &l2);

// Setup-mode instructions (join the Wi-Fi network, open the page).
void drawSetupScreen(Canvas6 &c, const StatusInfo &st, const char *apName, unsigned long timeoutMin);
