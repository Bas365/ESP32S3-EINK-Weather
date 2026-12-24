/* Settings for the 13.3" Spectra 6 (Seeed XIAO ePaper DIY Kit EE02) build.
 *
 * Wi-Fi, location and city come from include/secrets.h, the same file the
 * 7.5" build uses. Optional extra in secrets.h:
 *   #define SECRET_STATION_ID "ICHRIS123"   // shown beside the city
 */
#pragma once
#include <Arduino.h>
#include "secrets.h"

// -----------------------------------------------------------------------------
// STAY AWAKE (USB power)
//   1 = never deep sleep. The board stays awake, redraws every
//       REFRESH_MINUTES, and USB stays connected so you can flash it from
//       PlatformIO without pressing BOOT. Use this while powered from a laptop.
//   0 = deep sleep between refreshes (use once it runs on a battery).
// You can also override it from platformio.ini with -D STAY_AWAKE=0
// -----------------------------------------------------------------------------
#ifndef STAY_AWAKE
#define STAY_AWAKE 0
#endif

// Minutes between refreshes. A full colour refresh takes ~20-30 s and
// flashes, so don't go much below 15.
#ifndef REFRESH_MINUTES
#define REFRESH_MINUTES 60
#endif

// No refreshes overnight when on battery: the last one is at 22:00 and the
// next at 06:00 (ignored when STAY_AWAKE is 1). Buttons still work overnight.
#define BED_TIME 23
#define WAKE_TIME 6

// Set to 1 if the picture comes out upside down for the way you mount it.
#ifndef ROTATE_180
#define ROTATE_180 0
#endif

// -----------------------------------------------------------------------------
// LOCATION / TIME
// -----------------------------------------------------------------------------
// Station ID shown beside the city. Uses SECRET_WU_STATION_ID (as on the
// 7.5" underground build) if secrets.h has it, else SECRET_STATION_ID.
#ifndef SECRET_STATION_ID
#ifdef SECRET_WU_STATION_ID
#define SECRET_STATION_ID SECRET_WU_STATION_ID
#else
#define SECRET_STATION_ID ""
#endif
#endif
#define TIMEZONE_POSIX "NZST-12NZDT,M9.5.0,M4.1.0/3"
#define NTP_SERVER_1 "pool.ntp.org"
#define NTP_SERVER_2 "time.nist.gov"

// -----------------------------------------------------------------------------
// EE02 BOARD PINS (same XIAO ESP32-S3 Plus carrier family as the 7.5" kit)
// The panel itself is driven by the Seeed_GFX library (pins set inside it).
// -----------------------------------------------------------------------------
#define PIN13_BAT_ADC 1      // battery divider (1M + 1M)
#define PIN13_VBAT_SWITCH 6  // divider load switch, active HIGH
#define PIN13_EPD_PWR 43     // panel power rail enable
// User buttons. Seeed's driver boards wire KEY1/KEY2/KEY3 to GPIO2/3/5
// (the 7.5" build's setup button "KEY3" is GPIO5). Swap the numbers here if
// a button does the wrong thing; the serial log names the GPIO pressed.
#ifndef PIN13_KEY_REFRESH
#define PIN13_KEY_REFRESH 2  // KEY1: refresh the forecast now
#endif
#ifndef PIN13_KEY_PHOTO
#define PIN13_KEY_PHOTO 3    // KEY2: swap forecast <-> photo
#endif
#ifndef PIN13_KEY_SETUP
#define PIN13_KEY_SETUP 5    // KEY3: setup mode
#endif

#define BAT_MIN_MV 3000
#define BAT_MAX_MV 4200
#define BAT_NONE_MV 1000     // below this we assume no battery (USB only)

#define WIFI_TIMEOUT_MS 20000
#define HTTP_TIMEOUT_MS 20000
