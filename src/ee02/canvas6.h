/* Landscape 1600x1200 six-colour drawing canvas.
 *
 * An Adafruit_GFX subclass backed by a 4-bit-per-pixel buffer in PSRAM, so the
 * existing Montserrat GFX fonts and lmarzen icons draw exactly as they do on
 * the 7.5" build. panel13.cpp copies it to the panel when finished.
 */
#pragma once
#include <Adafruit_GFX.h>

enum : uint16_t { C_WHITE = 0, C_BLACK = 1, C_RED = 2, C_YELLOW = 3, C_BLUE = 4, C_GREEN = 5 };

enum Align { A_LEFT, A_CENTER, A_RIGHT };

class Canvas6 : public Adafruit_GFX {
public:
  static const int16_t WIDTH = 1600, HEIGHT = 1200;
  Canvas6() : Adafruit_GFX(WIDTH, HEIGHT) {}
  bool begin();
  void drawPixel(int16_t x, int16_t y, uint16_t color) override;
  void fillScreen(uint16_t color) override;
  uint8_t getPixel(int16_t x, int16_t y) const;
  // Copy a whole picture in this canvas's own packed format: 1600x1200,
  // row by row, 2 pixels per byte (high nibble = even x), values C_WHITE..C_GREEN.
  static const size_t PACKED_BYTES = (size_t)WIDTH * HEIGHT / 2;
  void loadPacked(const uint8_t *src);

  // helpers used by the layout
  void text(int16_t x, int16_t y, const String &s, const GFXfont *f, uint16_t c, Align a = A_LEFT);
  int16_t textWidth(const String &s, const GFXfont *f);
  void icon(int16_t x, int16_t y, const uint8_t *bmp, int16_t w, int16_t h, uint16_t c);
  void hline(int16_t x0, int16_t x1, int16_t y, uint16_t c, int16_t t = 1);
  void vline(int16_t x, int16_t y0, int16_t y1, uint16_t c, int16_t t = 1);
  void dottedH(int16_t x0, int16_t x1, int16_t y, uint16_t c, int16_t on = 1, int16_t off = 3);
  void dottedV(int16_t x, int16_t y0, int16_t y1, uint16_t c, int16_t on = 1, int16_t off = 3);
  void thickLine(float x0, float y0, float x1, float y1, uint16_t c, int16_t t);
  void dashedLine(float x0, float y0, float x1, float y1, uint16_t c, int16_t t, float &phase,
                  float on = 8, float off = 6);
  void windArrow(float cx, float cy, float degFrom, float len, uint16_t c, int16_t t);

private:
  uint8_t *buf = nullptr;  // 2 pixels per byte, high nibble = even x
};
