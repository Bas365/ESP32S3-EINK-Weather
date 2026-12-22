/* 13.3" Spectra 6 forecast display (Seeed XIAO ePaper DIY Kit EE02).
 *
 * Each cycle: read battery, join Wi-Fi, sync time, fetch a 10-day hourly
 * forecast from Open-Meteo, draw layout A, refresh the panel.
 *
 * STAY_AWAKE (config13.h) = 1 keeps the board awake between refreshes so it
 * can be reflashed over USB without pressing BOOT.
 *
 * Any user button (PIN13_KEYS) starts the setup portal: press it any time while
 * awake, hold it while resetting, or press it to wake from deep sleep.
 */
#include <Arduino.h>
#include <WiFi.h>
#include <esp_sleep.h>
#include <time.h>

#include "canvas6.h"
#include "config13.h"
#include "forecast13.h"
#include "layout13.h"
#include "panel13.h"
#include "portal13.h"
#include "settings13.h"

static Canvas6 canvas;
static Forecast fc;
static uint32_t lastRun = 0;
static uint32_t nextGapMs = (uint32_t)REFRESH_MINUTES * 60UL * 1000UL;
static bool haveGoodForecast = false;  // a forecast is already on the panel
#define RETRY_MINUTES 5

static const char *DOW_LONG[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
static const char *MONTHS[] = {"January", "February", "March", "April", "May", "June", "July",
                               "August", "September", "October", "November", "December"};

static int readBatteryPercent() {
  pinMode(PIN13_VBAT_SWITCH, OUTPUT);
  digitalWrite(PIN13_VBAT_SWITCH, HIGH);
  delay(10);
  uint32_t sum = 0;
  for (int i = 0; i < 8; ++i) sum += analogReadMilliVolts(PIN13_BAT_ADC);
  digitalWrite(PIN13_VBAT_SWITCH, LOW);
  uint32_t mv = (sum / 8) * 2;  // 1M + 1M divider
  Serial.printf("[battery] %lu mV\n", (unsigned long)mv);
  if (mv < BAT_NONE_MV) return -1;  // no battery fitted: running on USB
  if (mv <= BAT_MIN_MV) return 0;
  float x = (float)(mv - BAT_MIN_MV) / (BAT_MAX_MV - BAT_MIN_MV);
  int p = (int)(105 - (105 / (1 + powf(1.724f * x, 5.5f))));  // same curve as the 7.5"
  return constrain(p, 0, 100);
}

static int connectWiFi() {
  if (cfg.ssid.isEmpty()) {
    Serial.println("[wifi] no network set: press a button for setup");
    return 0;
  }
  WiFi.mode(WIFI_STA);
  WiFi.begin(cfg.ssid.c_str(), cfg.pass.c_str());
  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < WIFI_TIMEOUT_MS) delay(100);
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("[wifi] failed to connect");
    return 0;
  }
  int rssi = WiFi.RSSI();
  Serial.printf("[wifi] connected, RSSI %d, IP %s\n", rssi, WiFi.localIP().toString().c_str());
  return rssi == 0 ? -1 : rssi;
}

static bool syncTime(tm &now) {
  configTzTime(TIMEZONE_POSIX, NTP_SERVER_1, NTP_SERVER_2);
  uint32_t t0 = millis();
  while (millis() - t0 < 20000) {
    if (getLocalTime(&now, 500) && now.tm_year > 120) return true;
  }
  return false;
}

static void runCycle() {
  lastRun = millis();
  StatusInfo st;
  st.city = cfg.city;
  st.station = cfg.station;
  st.batteryPct = readBatteryPercent();
  st.rssi = connectWiFi();

  tm now = {};
  bool haveTime = st.rssi != 0 && syncTime(now);
  if (haveTime) {
    char buf[64];
    snprintf(buf, sizeof(buf), "%s %d %s %d", DOW_LONG[now.tm_wday], now.tm_mday, MONTHS[now.tm_mon],
             now.tm_year + 1900);
    st.date = buf;
    snprintf(buf, sizeof(buf), "%02d:%02d", now.tm_hour, now.tm_min);
    st.updated = buf;
  } else {
    st.date = "";
    st.updated = "--:--";
  }

  if ((st.rssi == 0 || !haveTime) && haveGoodForecast) {
    Serial.printf("[cycle] no Wi-Fi/time, keeping previous screen, retry in %d min\n", RETRY_MINUTES);
    WiFi.disconnect(true);
    WiFi.mode(WIFI_OFF);
    nextGapMs = RETRY_MINUTES * 60UL * 1000UL;
    return;
  }
  if (st.rssi == 0) {
    drawMessage(canvas, st, "Wi-Fi not connected", cfg.ssid.isEmpty() ? String("Press a side button to set up Wi-Fi")
                                                   : String("Network \"") + cfg.ssid + "\". Press a side button to change it");
  } else if (!haveTime) {
    drawMessage(canvas, st, "Could not get the time", "NTP server did not answer");
  } else {
    // Lat/lon left blank in setup: look them up from the station once
    if ((cfg.lat.isEmpty() || cfg.lon.isEmpty()) && !cfg.station.isEmpty() && !cfg.wuKey.isEmpty()) {
      String la, lo;
      if (fetchStationCoords(cfg.station, cfg.wuKey, la, lo) == 200) {
        saveResolvedCoords(la, lo);
        portalRememberCoords(la, lo);
      }
    }
    int code = 0;
    if (cfg.lat.isEmpty() || cfg.lon.isEmpty()) code = -3;  // no location yet
    // Open-Meteo occasionally times out or drops the connection: try a few times
    for (int attempt = 1; code != -3 && attempt <= 3; ++attempt) {
      code = fetchForecast(fc, cfg.lat.c_str(), cfg.lon.c_str());
      if (code == 200) break;
      Serial.printf("[forecast] attempt %d failed (%d)\n", attempt, code);
      delay(5000);
    }
    if (code == 200) {
      drawLayoutA(canvas, fc, st, mktime(&now));
      haveGoodForecast = true;
    } else if (haveGoodForecast) {
      // Keep the last good forecast on screen (its "Updated" time stays
      // honest) and try again soon instead of showing an error page.
      Serial.printf("[forecast] keeping previous screen, retry in %d min\n", RETRY_MINUTES);
      WiFi.disconnect(true);
      WiFi.mode(WIFI_OFF);
      nextGapMs = RETRY_MINUTES * 60UL * 1000UL;
      return;
    } else {
      if (code == -3)
        drawMessage(canvas, st, "Location not set", "Press a side button and enter a location or station");
      else
        drawMessage(canvas, st, "Forecast unavailable", String("Open-Meteo error ") + code);
    }
  }
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);

  panelShow(canvas);
  nextGapMs = (uint32_t)REFRESH_MINUTES * 60UL * 1000UL;
  if (!haveGoodForecast) nextGapMs = RETRY_MINUTES * 60UL * 1000UL;  // error page: retry soon
}

static const uint8_t KEYS[] = PIN13_KEYS;

static bool keyHeld() {
  for (uint8_t k : KEYS) {
    pinMode(k, INPUT_PULLUP);
    if (digitalRead(k) == LOW) return true;
  }
  return false;
}

static void enterSetupMode() {
  Serial.println("[setup] button - entering setup mode");
  StatusInfo st;
  st.city = cfg.city;
  st.station = cfg.station;
  st.batteryPct = readBatteryPercent();
  st.rssi = 0;
  st.date = "";
  st.updated = "--:--";
  drawSetupScreen(canvas, st, SETUP_AP_SSID, SETUP_PORTAL_TIMEOUT_MS / 60000UL);
  panelShow(canvas);
  runSetupPortal();  // restarts the board itself on save
  ESP.restart();     // timed out: restart to resume normal refreshes
}

static void goToSleep() {
  tm now = {};
  uint64_t secs = (uint64_t)REFRESH_MINUTES * 60;
  if (getLocalTime(&now, 100)) {
    int h = now.tm_hour;
    if (h >= BED_TIME || h < WAKE_TIME) {  // skip overnight refreshes
      int hoursLeft = (WAKE_TIME - h + 24) % 24;
      secs = (uint64_t)hoursLeft * 3600 - now.tm_min * 60 - now.tm_sec;
    }
  }
  Serial.printf("[sleep] deep sleep for %llu s\n", (unsigned long long)secs);
  panelSleep();
  Serial.flush();
  esp_sleep_enable_timer_wakeup(secs * 1000000ULL);
  uint64_t mask = 0;
  for (uint8_t k : KEYS) mask |= 1ULL << k;
  esp_sleep_enable_ext1_wakeup(mask, ESP_EXT1_WAKEUP_ANY_LOW);
  esp_deep_sleep_start();
}

void setup() {
  Serial.begin(115200);
  delay(1500);  // let USB serial attach
  Serial.printf("\n13.3\" forecast display  STAY_AWAKE=%d  refresh=%d min\n", STAY_AWAKE, REFRESH_MINUTES);
  if (!canvas.begin()) {
    Serial.println("[canvas] could not allocate 960 KB frame buffer - is PSRAM enabled?");
  }
  loadSettings();
  bool keyWake = esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_EXT1;
  if (keyWake || keyHeld() || cfg.ssid.isEmpty()) enterSetupMode();  // never returns
  runCycle();
#if !STAY_AWAKE
  goToSleep();
#endif
}

void loop() {
#if STAY_AWAKE
  // Board stays awake (USB stays up for flashing). Redraw on schedule.
  if (keyHeld()) {
    delay(50);  // debounce
    if (keyHeld()) enterSetupMode();
  }
  if (millis() - lastRun >= nextGapMs) runCycle();
  delay(50);
#endif
}
