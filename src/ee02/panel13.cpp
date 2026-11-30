/* Copies the landscape Canvas6 onto the 13.3" Spectra 6 panel via Seeed_GFX.
 *
 * Seeed_GFX is configured for the EE02 board + T133A01 panel by
 * BOARD_SCREEN_COMBO=510 and USE_XIAO_EPAPER_DISPLAY_BOARD_EE02 (set in
 * platformio.ini and include/driver.h). Its EPaper object is native portrait
 * (1200 wide x 1600 tall), so we rotate while copying.
 *
 * Only this file includes TFT_eSPI.h, to keep Seeed_GFX and Adafruit_GFX apart.
 */
#include "panel13.h"
#include "config13.h"
#include <TFT_eSPI.h>

#ifndef EPAPER_ENABLE
#error "Seeed_GFX is not set up for the EE02 board. Check BOARD_SCREEN_COMBO / USE_XIAO_EPAPER_DISPLAY_BOARD_EE02 in platformio.ini."
#endif

static EPaper epaper;
static bool started = false;

static uint16_t toTft(uint8_t c) {
  switch (c) {
    case C_BLACK: return TFT_BLACK;
    case C_RED: return TFT_RED;
    case C_YELLOW: return TFT_YELLOW;
    case C_BLUE: return TFT_BLUE;
    case C_GREEN: return TFT_GREEN;
    default: return TFT_WHITE;
  }
}

void panelShow(Canvas6 &cv) {
  pinMode(PIN13_EPD_PWR, OUTPUT);
  digitalWrite(PIN13_EPD_PWR, HIGH);
  delay(10);
  if (!started) {
    epaper.begin();
    started = true;
  }
  const int16_t pw = epaper.width(), ph = epaper.height();
  Serial.printf("[panel] native %dx%d\n", pw, ph);
  epaper.fillScreen(TFT_WHITE);
  if (pw >= ph) {
    // panel already landscape
    for (int16_t y = 0; y < ph && y < Canvas6::HEIGHT; ++y)
      for (int16_t x = 0; x < pw && x < Canvas6::WIDTH; ++x) {
        uint8_t c = ROTATE_180 ? cv.getPixel(Canvas6::WIDTH - 1 - x, Canvas6::HEIGHT - 1 - y)
                               : cv.getPixel(x, y);
        if (c != C_WHITE) epaper.drawPixel(x, y, toTft(c));
      }
  } else {
    // portrait panel: landscape (x, y) -> portrait (H-1-y, x)
    for (int16_t py = 0; py < ph; ++py)
      for (int16_t px = 0; px < pw; ++px) {
        int16_t x = py, y = Canvas6::HEIGHT - 1 - px;
        if (ROTATE_180) {
          x = Canvas6::WIDTH - 1 - x;
          y = Canvas6::HEIGHT - 1 - y;
        }
        uint8_t c = cv.getPixel(x, y);
        if (c != C_WHITE) epaper.drawPixel(px, py, toTft(c));
      }
  }
  Serial.println("[panel] refreshing (takes ~20-30 s)...");
  uint32_t t0 = millis();
  epaper.update();
  Serial.printf("[panel] done in %lu ms\n", (unsigned long)(millis() - t0));
}

// Deep-sleep the panel controller. After this it needs begin() (a reset)
// again, so only call it right before the ESP32 itself deep sleeps.
void panelSleep() {
  if (started) epaper.sleep();
}
