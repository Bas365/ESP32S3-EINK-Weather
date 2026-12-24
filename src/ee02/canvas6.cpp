#include "canvas6.h"
#include <esp_heap_caps.h>
#include <math.h>
#include <algorithm>

bool Canvas6::begin() {
  if (buf) return true;
  size_t n = (size_t)WIDTH * HEIGHT / 2;
  buf = (uint8_t *)heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!buf) buf = (uint8_t *)malloc(n);
  if (!buf) return false;
  fillScreen(C_WHITE);
  return true;
}

void Canvas6::drawPixel(int16_t x, int16_t y, uint16_t color) {
  if (!buf || x < 0 || y < 0 || x >= WIDTH || y >= HEIGHT) return;
  size_t i = ((size_t)y * WIDTH + x) >> 1;
  uint8_t c = color & 0x0F;
  if (x & 1)
    buf[i] = (buf[i] & 0xF0) | c;
  else
    buf[i] = (buf[i] & 0x0F) | (c << 4);
}

void Canvas6::loadPacked(const uint8_t *src) {
  if (buf) memcpy(buf, src, PACKED_BYTES);
}

void Canvas6::fillScreen(uint16_t color) {
  if (!buf) return;
  uint8_t c = color & 0x0F;
  memset(buf, (c << 4) | c, (size_t)WIDTH * HEIGHT / 2);
}

uint8_t Canvas6::getPixel(int16_t x, int16_t y) const {
  if (!buf || x < 0 || y < 0 || x >= WIDTH || y >= HEIGHT) return C_WHITE;
  uint8_t b = buf[((size_t)y * WIDTH + x) >> 1];
  return (x & 1) ? (b & 0x0F) : (b >> 4);
}

int16_t Canvas6::textWidth(const String &s, const GFXfont *f) {
  // sum of glyph advances (what print() moves the cursor by)
  int16_t adv = 0;
  for (size_t i = 0; i < s.length(); ++i) {
    uint8_t ch = (uint8_t)s[i];
    if (ch < f->first || ch > f->last) continue;
    adv += pgm_read_byte(&f->glyph[ch - f->first].xAdvance);
  }
  return adv;
}

void Canvas6::text(int16_t x, int16_t y, const String &s, const GFXfont *f, uint16_t c, Align a) {
  int16_t w = textWidth(s, f);
  if (a == A_RIGHT) x -= w;
  else if (a == A_CENTER) x -= w / 2;
  setFont(f);
  setTextColor(c);
  setTextWrap(false);
  setCursor(x, y);
  print(s);
}

// lmarzen icons are "inverted": 0 bits are ink (GxEPD2 drawInvertedBitmap)
void Canvas6::icon(int16_t x, int16_t y, const uint8_t *bmp, int16_t w, int16_t h, uint16_t c) {
  int16_t bw = (w + 7) / 8;
  for (int16_t j = 0; j < h; ++j)
    for (int16_t i = 0; i < w; ++i) {
      uint8_t b = pgm_read_byte(&bmp[j * bw + i / 8]);
      if (!(b & (0x80 >> (i & 7)))) drawPixel(x + i, y + j, c);
    }
}

void Canvas6::hline(int16_t x0, int16_t x1, int16_t y, uint16_t c, int16_t t) {
  if (x1 < x0) std::swap(x0, x1);
  fillRect(x0, y, x1 - x0 + 1, t, c);
}

void Canvas6::vline(int16_t x, int16_t y0, int16_t y1, uint16_t c, int16_t t) {
  if (y1 < y0) std::swap(y0, y1);
  fillRect(x, y0, t, y1 - y0 + 1, c);
}

void Canvas6::dottedH(int16_t x0, int16_t x1, int16_t y, uint16_t c, int16_t on, int16_t off) {
  for (int16_t x = x0; x <= x1; ++x)
    if ((x - x0) % (on + off) < on) drawPixel(x, y, c);
}

void Canvas6::dottedV(int16_t x, int16_t y0, int16_t y1, uint16_t c, int16_t on, int16_t off) {
  for (int16_t y = y0; y <= y1; ++y)
    if ((y - y0) % (on + off) < on) drawPixel(x, y, c);
}

// round-capped thick line: stamp discs along the segment
void Canvas6::thickLine(float x0, float y0, float x1, float y1, uint16_t c, int16_t t) {
  if (t <= 1) {
    drawLine(lroundf(x0), lroundf(y0), lroundf(x1), lroundf(y1), c);
    return;
  }
  float len = hypotf(x1 - x0, y1 - y0);
  int n = max(1, (int)ceilf(len));
  float r = t / 2.0f;
  for (int i = 0; i <= n; ++i) {
    float x = x0 + (x1 - x0) * i / n, y = y0 + (y1 - y0) * i / n;
    if (t <= 2)
      fillRect(lroundf(x - r), lroundf(y - r), t, t, c);
    else
      fillCircle(lroundf(x), lroundf(y), (int16_t)floorf(r), c);
  }
}

void Canvas6::dashedLine(float x0, float y0, float x1, float y1, uint16_t c, int16_t t, float &phase,
                         float on, float off) {
  float len = hypotf(x1 - x0, y1 - y0);
  int n = max(1, (int)len);
  for (int i = 0; i < n; ++i) {
    if (fmodf(phase, on + off) < on) {
      float x = x0 + (x1 - x0) * i / n, y = y0 + (y1 - y0) * i / n;
      fillRect(lroundf(x - t / 2.0f), lroundf(y - t / 2.0f), t, t, c);
    }
    phase += len / n;
  }
}

// Arrow points the way the wind blows TO (degFrom = meteorological direction)
void Canvas6::windArrow(float cx, float cy, float degFrom, float len, uint16_t c, int16_t t) {
  float a = (degFrom + 180.0f) * (float)M_PI / 180.0f;
  float dx = sinf(a), dy = -cosf(a);
  float x0 = cx - dx * len / 2, y0 = cy - dy * len / 2;
  float x1 = cx + dx * len / 2, y1 = cy + dy * len / 2;
  thickLine(x0, y0, x1, y1, c, t);
  float hl = max(6.0f, len * 0.42f);
  float px = -dy, py = dx;
  fillTriangle(lroundf(x1 + dx * 2), lroundf(y1 + dy * 2),
               lroundf(x1 - dx * hl + px * hl * 0.55f), lroundf(y1 - dy * hl + py * hl * 0.55f),
               lroundf(x1 - dx * hl - px * hl * 0.55f), lroundf(y1 - dy * hl - py * hl * 0.55f), c);
}
