/* 13.3" Spectra 6 forecast display (Seeed XIAO ePaper DIY Kit EE02).
 *
 * Each cycle: read battery, join Wi-Fi, sync time, fetch a 10-day hourly
 * forecast from Open-Meteo, draw layout A, refresh the panel.
 *
 * STAY_AWAKE (config13.h) = 1 keeps the board awake between refreshes so it
 * can be reflashed over USB without pressing BOOT.
 *
 * Buttons (config13.h): KEY1 refreshes the forecast, KEY2 swaps between the
 * forecast and a photo, KEY3 opens setup mode. They work while awake, held
 * while resetting, and wake the board from deep sleep (overnight too).
 */
#include <Arduino.h>
#include <WiFi.h>
#include <driver/rtc_io.h>
#include <esp_sleep.h>
#include <time.h>

#include "canvas6.h"
#include "config13.h"
#include "forecast13.h"
#include "layout13.h"
#include "panel13.h"
#include "portal13.h"
#include "settings13.h"

// Optional photo for KEY2: src/ee02/photo13_data.h (git-ignored, personal).
// It defines PHOTO13_PACKED[960000], packed like Canvas6 (see canvas6.h).
#if defined(__has_include)
#if __has_include("photo13_data.h")
#include "photo13_data.h"
#define HAVE_PHOTO 1
#endif
#endif
#ifndef HAVE_PHOTO
#define HAVE_PHOTO 0
#endif

static Canvas6 canvas;
static Forecast fc;
static uint32_t lastRun = 0;
static uint32_t nextGapMs = (uint32_t)REFRESH_MINUTES * 60UL * 1000UL;
RTC_DATA_ATTR static bool haveGoodForecast = false;  // a forecast is already on the panel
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
    Serial.println("[wifi] no network set: press KEY3 for setup");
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
    drawMessage(canvas, st, "Wi-Fi not connected", cfg.ssid.isEmpty() ? String("Press KEY3 to set up Wi-Fi")
                                                   : String("Network \"") + cfg.ssid + "\". Press KEY3 to change it");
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
      // Day cards from Weather Underground where it has them (graphs stay Open-Meteo)
      fetchWuDaily(fc, cfg.lat, cfg.lon, cfg.wuKey, nullptr);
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
        drawMessage(canvas, st, "Location not set", "Press KEY3 and enter a location or station");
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

// ---------------------------------------------------------------------------
// Buttons
//   KEY1 = refresh the forecast now
//   KEY2 = swap between the forecast and the photo
//   KEY3 = setup mode (Wi-Fi, location, station, API key)
// RESET restarts on the forecast.
// ---------------------------------------------------------------------------
static const uint8_t KEYS[] = {PIN13_KEY_REFRESH, PIN13_KEY_PHOTO, PIN13_KEY_SETUP};

// Kept through deep sleep (cleared by RESET or power loss)
RTC_DATA_ATTR static bool photoMode = false;

static bool pressed(uint8_t pin) {
  pinMode(pin, INPUT_PULLUP);
  return digitalRead(pin) == LOW;
}

// Which key is down right now (0 if none), with a short debounce
static uint8_t keyDown() {
  for (uint8_t k : KEYS) {
    if (pressed(k)) {
      delay(30);
      if (pressed(k)) return k;
    }
  }
  return 0;
}

static void waitRelease(uint8_t pin) {
  uint32_t t0 = millis();
  while (pressed(pin) && millis() - t0 < 3000) delay(10);
}

static void enterSetupMode() {
  Serial.println("[setup] KEY3 - entering setup mode");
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
  photoMode = false;
  ESP.restart();     // timed out: restart to resume normal refreshes
}

static void showPhoto() {
#if HAVE_PHOTO
  Serial.println("[photo] showing photo");
  canvas.loadPacked(PHOTO13_PACKED);
  haveGoodForecast = false;  // the forecast is no longer on screen
#else
  Serial.println("[photo] no photo built in (src/ee02/photo13_data.h missing)");
  StatusInfo st;
  st.city = cfg.city;
  st.station = cfg.station;
  st.batteryPct = readBatteryPercent();
  st.rssi = 0;
  st.date = "";
  st.updated = "--:--";
  drawMessage(canvas, st, "No photo in this build", "Press KEY2 again for the forecast");
  haveGoodForecast = false;
#endif
  panelShow(canvas);
}

static void handleKey(uint8_t k) {
  if (k == PIN13_KEY_SETUP) {
    enterSetupMode();  // never returns
  } else if (k == PIN13_KEY_PHOTO) {
    photoMode = !photoMode;
    Serial.printf("[key] KEY2 - %s\n", photoMode ? "photo" : "forecast");
    if (photoMode)
      showPhoto();
    else
      runCycle();
  } else if (k == PIN13_KEY_REFRESH) {
    Serial.println("[key] KEY1 - refresh forecast");
    photoMode = false;
    runCycle();
  }
}

// Seconds until the next refresh: the next whole REFRESH_MINUTES slot
// (top of the hour when it is 60), pushed to WAKE_TIME if that slot falls
// between BED_TIME and WAKE_TIME.
static uint64_t secondsToNextRefresh() {
  tm now = {};
  if (!getLocalTime(&now, 100)) return (uint64_t)REFRESH_MINUTES * 60;  // no clock yet
  const long slot = (long)REFRESH_MINUTES * 60;
  long sinceMidnight = now.tm_hour * 3600L + now.tm_min * 60L + now.tm_sec;
  long next = (sinceMidnight / slot + 1) * slot;  // may pass midnight
  int h = (int)((next / 3600) % 24);
  if (h >= BED_TIME || h < WAKE_TIME) {
    long wake = WAKE_TIME * 3600L;
    next = wake > sinceMidnight ? wake : wake + 24 * 3600L;
  }
  long secs = next - sinceMidnight;
  return secs < 60 ? 60 : (uint64_t)secs;
}

static void goToSleep() {
  panelSleep();
  digitalWrite(PIN13_EPD_PWR, LOW);  // panel power off while asleep
  if (photoMode) {
    Serial.println("[sleep] photo showing - sleeping until a button is pressed");
  } else {
    uint64_t secs = secondsToNextRefresh();
    Serial.printf("[sleep] deep sleep for %llu s\n", (unsigned long long)secs);
    esp_sleep_enable_timer_wakeup(secs * 1000000ULL);
  }
  // Every button wakes the board, overnight too
  uint64_t mask = 0;
  for (uint8_t k : KEYS) {
    mask |= 1ULL << k;
    rtc_gpio_pullup_en((gpio_num_t)k);
    rtc_gpio_pulldown_dis((gpio_num_t)k);
  }
  esp_sleep_enable_ext1_wakeup(mask, ESP_EXT1_WAKEUP_ANY_LOW);
  Serial.flush();
  esp_deep_sleep_start();
}

// Which button woke us from deep sleep (0 if it wasn't a button)
static uint8_t wakeKey() {
  if (esp_sleep_get_wakeup_cause() != ESP_SLEEP_WAKEUP_EXT1) return 0;
  uint64_t st = esp_sleep_get_ext1_wakeup_status();
  for (uint8_t k : KEYS)
    if (st & (1ULL << k)) return k;
  return 0;
}

void setup() {
  Serial.begin(115200);
  delay(STAY_AWAKE ? 1500 : 200);  // let USB serial attach
  Serial.printf("\n13.3\" forecast display  STAY_AWAKE=%d  refresh=%d min  photo=%d\n", STAY_AWAKE,
                REFRESH_MINUTES, HAVE_PHOTO);
  setenv("TZ", TIMEZONE_POSIX, 1);  // clock survives deep sleep, the time zone doesn't
  tzset();
  if (!canvas.begin()) {
    Serial.println("[canvas] could not allocate 960 KB frame buffer - is PSRAM enabled?");
  }
  loadSettings();

  esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();
  uint8_t k = wakeKey();
  if (!k && cause != ESP_SLEEP_WAKEUP_TIMER) k = keyDown();  // held while RESET / power on
  if (cfg.ssid.isEmpty()) k = PIN13_KEY_SETUP;                 // nothing set up yet
  Serial.printf("[boot] wake cause %d, key GPIO%d, photo mode %d\n", (int)cause, k, photoMode);

  if (k) {
    handleKey(k);
    waitRelease(k);
  } else if (cause == ESP_SLEEP_WAKEUP_TIMER && photoMode) {
    // shouldn't happen (no timer in photo mode), keep the photo
  } else {
    photoMode = false;
    runCycle();
  }
#if !STAY_AWAKE
  goToSleep();
#endif
}

void loop() {
#if STAY_AWAKE
  // Board stays awake (USB stays up for flashing). Redraw on schedule.
  uint8_t k = keyDown();
  if (k) {
    handleKey(k);
    waitRelease(k);
  }
  if (!photoMode && millis() - lastRun >= nextGapMs) runCycle();
  delay(50);
#endif
}
