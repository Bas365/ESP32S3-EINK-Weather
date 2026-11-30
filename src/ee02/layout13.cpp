/* Layout A for the 13.3" panel, ported from the approved mock-up
 * (opt1.py in the project's 13in-layouts folder). All coordinates are in the
 * 1600x1200 landscape canvas.
 */
#include "layout13.h"
#include <Adafruit_GFX.h>
#include <math.h>

#include "fonts/Montserrat_Regular.h"

#include "icons/64x64/wi_day_sunny_64x64.h"
#include "icons/64x64/wi_day_cloudy_64x64.h"
#include "icons/64x64/wi_cloudy_64x64.h"
#include "icons/64x64/wi_fog_64x64.h"
#include "icons/64x64/wi_day_sprinkle_64x64.h"
#include "icons/64x64/wi_day_rain_64x64.h"
#include "icons/64x64/wi_rain_64x64.h"
#include "icons/64x64/wi_rain_mix_64x64.h"
#include "icons/64x64/wi_snow_64x64.h"
#include "icons/64x64/wi_day_showers_64x64.h"
#include "icons/64x64/wi_thunderstorm_64x64.h"
#include "icons/64x64/wi_day_windy_64x64.h"
#include "icons/64x64/wi_na_64x64.h"
#include "icons/32x32/battery_0_bar_90deg_32x32.h"
#include "icons/32x32/battery_1_bar_90deg_32x32.h"
#include "icons/32x32/battery_2_bar_90deg_32x32.h"
#include "icons/32x32/battery_3_bar_90deg_32x32.h"
#include "icons/32x32/battery_4_bar_90deg_32x32.h"
#include "icons/32x32/battery_5_bar_90deg_32x32.h"
#include "icons/32x32/battery_6_bar_90deg_32x32.h"
#include "icons/32x32/battery_full_90deg_32x32.h"
#include "icons/32x32/battery_charging_full_90deg_32x32.h"
#include "icons/24x24/wifi_24x24.h"
#include "icons/24x24/wifi_3_bar_24x24.h"
#include "icons/24x24/wifi_2_bar_24x24.h"
#include "icons/24x24/wifi_1_bar_24x24.h"
#include "icons/24x24/wifi_x_24x24.h"
#include "icons/160x160/wi_cloud_down_160x160.h"

// ---------------------------------------------------------------- geometry --
static const int MX = 24, MY = 16;           // frame margins
static const int X0 = MX, X1 = 1600 - MX;    // 24 .. 1576
static const int STATUS_H = 52;              // 34 px on the 7.5", scaled up
static const int BODY_Y = MY + STATUS_H + 4; // 72
static const int PX0 = X0 + 66, PX1 = X1 - 66;
static const float DW = (PX1 - PX0) / 10.0f;

static const GFXfont *F8 = &Montserrat_Regular_8pt8b;
static const GFXfont *F9 = &Montserrat_Regular_9pt8b;
static const GFXfont *F10 = &Montserrat_Regular_10pt8b;
static const GFXfont *F11 = &Montserrat_Regular_11pt8b;
static const GFXfont *F12 = &Montserrat_Regular_12pt8b;
static const GFXfont *F16 = &Montserrat_Regular_16pt8b;
static const GFXfont *F18 = &Montserrat_Regular_18pt8b;
static const GFXfont *F22 = &Montserrat_Regular_22pt8b;

static const char *DOW[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
static const char *COMPASS[] = {"N", "NNE", "NE", "ENE", "E", "ESE", "SE", "SSE",
                                "S", "SSW", "SW", "WSW", "W", "WNW", "NW", "NNW"};
static const char *compass(float deg) {
  int i = (int)floorf((fmodf(deg + 360.0f, 360.0f) + 11.25f) / 22.5f) % 16;
  return COMPASS[i];
}

// ------------------------------------------------------------------ chart --
struct Chart {
  Canvas6 *c;
  int x0, y0, x1, y1;
  float lo, hi;
  float X(float h) const { return x0 + h * (x1 - x0) / (float)FC_HOURS; }
  float Y(float v) const { return y1 - (v - lo) * (y1 - y0) / (hi - lo); }
  float Y(float v, float l, float u) const { return y1 - (v - l) * (y1 - y0) / (u - l); }
};

typedef float FcHour::*Field;

static void series(const Chart &ch, const Forecast &fc, Field f, uint16_t col, int t,
                   bool dash = false, float lo = NAN, float hi = NAN) {
  float l = isnan(lo) ? ch.lo : lo, u = isnan(hi) ? ch.hi : hi;
  float phase = 0;
  for (int h = 0; h < FC_HOURS - 1; ++h) {
    float xa = ch.X(h + 0.5f), xb = ch.X(h + 1.5f);
    float ya = ch.Y(fc.h[h].*f, l, u), yb = ch.Y(fc.h[h + 1].*f, l, u);
    ya = constrain(ya, ch.y0, ch.y1);
    yb = constrain(yb, ch.y0, ch.y1);
    if (dash)
      ch.c->dashedLine(xa, ya, xb, yb, col, t, phase);
    else
      ch.c->thickLine(xa, ya, xb, yb, col, t);
  }
}

// sparse blue dots between sunset and sunrise: reads as a light night tint
static void night(const Chart &ch, const Forecast &fc) {
  const int step = 6;
  for (int d = -1; d < FC_DAYS; ++d) {
    float a, b;
    if (d < 0) {
      a = 0;
      b = (fc.d[0].sunrise - fc.start) / 3600.0f;
    } else {
      a = (fc.d[d].sunset - fc.start) / 3600.0f;
      b = d + 1 < FC_DAYS ? (fc.d[d + 1].sunrise - fc.start) / 3600.0f : FC_HOURS;
    }
    a = max(a, 0.0f);
    b = min(b, (float)FC_HOURS);
    if (b <= a) continue;
    int xa = (int)ch.X(a), xb = (int)ch.X(b);
    for (int y = ch.y0 + 1; y < ch.y1; ++y)
      for (int x = xa; x < xb; ++x)
        if (x % step == 0 && (y + ((x / step) % 2) * (step / 2)) % step == 0)
          ch.c->drawPixel(x, y, C_BLUE);
  }
}

static void frame(const Chart &ch, float nowH) {
  Canvas6 &c = *ch.c;
  for (int d = 1; d < FC_DAYS; ++d) c.vline((int)ch.X(d * 24), ch.y0, ch.y1, C_BLACK);
  if (nowH >= 0 && nowH < FC_HOURS) {
    int x = (int)ch.X(nowH);
    for (int y = ch.y0; y < ch.y1; y += 10) c.vline(x, y, min(y + 5, ch.y1), C_RED, 2);
  }
  c.drawRect(ch.x0, ch.y0, ch.x1 - ch.x0 + 1, ch.y1 - ch.y0 + 1, C_BLACK);
}

static void hgrid(const Chart &ch, float from, float to, float step) {
  for (float v = from; v <= to + 0.01f; v += step) ch.c->dottedH(ch.x0, ch.x1, (int)ch.Y(v), C_BLACK, 1, 4);
}

static void ylabels(const Chart &ch, float from, float to, float step, const char *suffix, bool right,
                    uint16_t col, float lo = NAN, float hi = NAN) {
  float l = isnan(lo) ? ch.lo : lo, u = isnan(hi) ? ch.hi : hi;
  for (float v = from; v <= to + 0.01f; v += step) {
    int y = (int)ch.Y(v, l, u);
    String s = String((int)lroundf(v)) + suffix;
    if (right)
      ch.c->text(ch.x1 + 8, y + 5, s, F9, col, A_LEFT);
    else
      ch.c->text(ch.x0 - 8, y + 5, s, F9, col, A_RIGHT);
  }
}

enum LegKind { L_LINE, L_DASH, L_DOT, L_BAR };
struct LegItem {
  const char *label;
  uint16_t col;
  LegKind kind;
};

static void label(const Chart &ch, const char *title, const LegItem *items, int n) {
  Canvas6 &c = *ch.c;
  c.fillRect(ch.x0 + 1, ch.y0 + 1, 8 + c.textWidth(title, F10) + 12, 26, C_WHITE);
  c.text(ch.x0 + 8, ch.y0 + 21, title, F10, C_BLACK);
  int total = 0;
  for (int i = 0; i < n; ++i) total += c.textWidth(items[i].label, F9) + 46;
  int x = ch.x1 - 10 - total, y = ch.y0 + 20;
  c.fillRect(x - 6, ch.y0 + 1, ch.x1 - x + 5, 26, C_WHITE);
  for (int i = 0; i < n; ++i) {
    const LegItem &it = items[i];
    switch (it.kind) {
      case L_LINE: c.fillRect(x, y - 6, 22, 3, it.col); break;
      case L_DASH:
        c.fillRect(x, y - 6, 8, 3, it.col);
        c.fillRect(x + 13, y - 6, 8, 3, it.col);
        break;
      case L_DOT:
        c.dottedH(x, x + 22, y - 5, it.col, 2, 2);
        c.dottedH(x, x + 22, y - 4, it.col, 2, 2);
        break;
      case L_BAR: c.fillRect(x + 4, y - 12, 14, 13, it.col); break;
    }
    c.text(x + 28, y, it.label, F9, C_BLACK);
    x += 28 + c.textWidth(it.label, F9) + 18;
  }
}

// ------------------------------------------------------------------ icons --
static const uint8_t *dayIcon(const FcDay &d, bool &wet) {
  int w = d.code;
  wet = w >= 51 && !(w >= 71 && w <= 77) && w != 85 && w != 86;
  if (w == 0 || w == 1) return d.gust > 50 ? wi_day_windy_64x64 : wi_day_sunny_64x64;
  if (w == 2) return d.gust > 50 ? wi_day_windy_64x64 : wi_day_cloudy_64x64;
  if (w == 3) return wi_cloudy_64x64;
  if (w == 45 || w == 48) return wi_fog_64x64;
  if (w >= 51 && w <= 57) return wi_day_sprinkle_64x64;
  if (w == 61) return wi_day_rain_64x64;
  if (w == 63 || w == 65) return wi_rain_64x64;
  if (w == 66 || w == 67) return wi_rain_mix_64x64;
  if ((w >= 71 && w <= 77) || w == 85 || w == 86) return wi_snow_64x64;
  if (w >= 80 && w <= 82) return wi_day_showers_64x64;
  if (w >= 95) return wi_thunderstorm_64x64;
  return wi_na_64x64;
}

static const uint8_t *batIcon(int p) {
  if (p < 0) return battery_charging_full_90deg_32x32;
  if (p >= 93) return battery_full_90deg_32x32;
  if (p >= 79) return battery_6_bar_90deg_32x32;
  if (p >= 65) return battery_5_bar_90deg_32x32;
  if (p >= 50) return battery_4_bar_90deg_32x32;
  if (p >= 36) return battery_3_bar_90deg_32x32;
  if (p >= 22) return battery_2_bar_90deg_32x32;
  if (p >= 8) return battery_1_bar_90deg_32x32;
  return battery_0_bar_90deg_32x32;
}

static const uint8_t *wifiIcon(int rssi) {
  if (rssi == 0) return wifi_x_24x24;
  if (rssi >= -50) return wifi_24x24;
  if (rssi >= -60) return wifi_3_bar_24x24;
  if (rssi >= -70) return wifi_2_bar_24x24;
  return wifi_1_bar_24x24;
}

// ------------------------------------------------------------- status bar --
// Same arrangement as the 7.5" drawLocationDate() + drawStatusBar():
// city (accent) left, date centred, "Updated hh:mm" + wifi + battery right.
static void statusBar(Canvas6 &c, const StatusInfo &st) {
  const int base = MY + 34;
  c.text(X0 + 6, base, st.city, F18, C_RED);
  if (st.station.length()) {
    int x = X0 + 6 + c.textWidth(st.city, F18) + 14;
    c.text(x, base, st.station, F11, C_BLACK);
  }
  c.text(800, base, st.date, F16, C_BLACK, A_CENTER);

  int pos = X1 - 6;
  bool low = st.batteryPct >= 0 && st.batteryPct <= 20;
  String bs = "USB";  // no battery fitted
  if (st.batteryPct >= 0) bs = String(st.batteryPct) + "%";
  c.text(pos, base, bs, F12, low ? C_RED : C_BLACK, A_RIGHT);
  pos -= c.textWidth(bs, F12) + 6;
  pos -= 32;
  c.icon(pos, MY + STATUS_H / 2 - 16, batIcon(st.batteryPct), 32, 32, low ? C_RED : C_BLACK);
  pos -= 10 + 24;
  c.icon(pos, MY + STATUS_H / 2 - 12, wifiIcon(st.rssi), 24, 24,
         (st.rssi != 0 && st.rssi >= -70) ? C_BLACK : C_RED);
  pos -= 10;
  c.text(pos, base, String("Updated ") + st.updated, F12, C_BLACK, A_RIGHT);
  c.hline(X0, X1, MY + STATUS_H, C_BLACK, 4);
}

// ------------------------------------------------------------------ helpers --
static void minmax(const Forecast &fc, Field f, float &mn, float &mx) {
  mn = 1e9;
  mx = -1e9;
  for (int h = 0; h < FC_HOURS; ++h) {
    mn = min(mn, fc.h[h].*f);
    mx = max(mx, fc.h[h].*f);
  }
}

static tm localTm(time_t t) {
  tm out;
  localtime_r(&t, &out);
  return out;
}

// ------------------------------------------------------------------ layout --
void drawLayoutA(Canvas6 &c, const Forecast &fc, const StatusInfo &st, time_t now) {
  c.fillScreen(C_WHITE);
  statusBar(c, st);
  const float nowH = (now - fc.start) / 3600.0f;

  // ---- day header strip ----
  const int hy0 = BODY_Y + 4, hy1 = BODY_Y + 196;
  for (int d = 0; d < FC_DAYS; ++d) {
    const FcDay &dy = fc.d[d];
    int x = (int)(PX0 + d * DW), cx = (int)(x + DW / 2);
    if (d == 0) c.fillRect(x + 2, hy0, (int)DW - 3, 6, C_YELLOW);
    if (d) c.vline(x, hy0 + 8, hy1 - 6, C_BLACK);
    tm t = localTm(dy.t + 12 * 3600);  // midday avoids DST edge cases
    bool weekend = t.tm_wday == 0 || t.tm_wday == 6;
    String lab = "Today";
    if (d) lab = String(DOW[t.tm_wday]) + " " + String(t.tm_mday);
    c.text(cx, hy0 + 34, lab, F12, weekend ? C_RED : C_BLACK, A_CENTER);
    bool wet;
    const uint8_t *ic = dayIcon(dy, wet);
    c.icon(cx - 32, hy0 + 42, ic, 64, 64, wet ? C_BLUE : C_BLACK);
    c.text(cx - 6, hy0 + 136, String((int)lroundf(dy.hi)) + "\xB0", F18, C_RED, A_RIGHT);
    c.text(cx + 6, hy0 + 136, String((int)lroundf(dy.lo)) + "\xB0", F18, C_BLUE, A_LEFT);
    String p = String((int)lroundf(dy.pop)) + "%";
    if (dy.mm >= 0.5f) p += "  " + String((int)lroundf(dy.mm)) + "mm";
    c.text(cx, hy0 + 166, p, F9, C_BLUE, A_CENTER);
    String w = String(compass(dy.dir)) + " " + String((int)lroundf(dy.spd));
    c.text(cx, hy0 + 188, w, F9, dy.gust > 50 ? C_RED : C_BLACK, A_CENTER);
  }
  c.hline(X0, X1, hy1, C_BLACK, 2);

  // ---- panel positions ----
  const int gap = 12;
  int y = hy1 + 14;
  Chart temp{&c, PX0, y, PX1, y + 268, 0, 30};
  y += 268 + gap;
  Chart rain{&c, PX0, y, PX1, y + 170, 0, 3};
  y += 170 + gap;
  Chart wind{&c, PX0, y, PX1, y + 210, 0, 80};
  y += 210 + gap;
  Chart hum{&c, PX0, y, PX1, y + 172, 0, 100};
  y += 172 + gap;

  Chart *all[] = {&temp, &rain, &wind, &hum};
  for (Chart *ch : all) {
    night(*ch, fc);
    frame(*ch, nowH);
  }

  // ---- temperature ----
  {
    float a, b, mn = 1e9, mx = -1e9;
    minmax(fc, &FcHour::T, a, b); mn = min(mn, a); mx = max(mx, b);
    minmax(fc, &FcHour::feels, a, b); mn = min(mn, a); mx = max(mx, b);
    minmax(fc, &FcHour::Td, a, b); mn = min(mn, a); mx = max(mx, b);
    temp.lo = floorf(mn / 5.0f) * 5.0f;
    temp.hi = ceilf((mx + 3.0f) / 5.0f) * 5.0f;  // headroom for the high labels
    if (temp.hi - temp.lo < 15) temp.hi = temp.lo + 15;
    hgrid(temp, temp.lo + 5, temp.hi - 5, 5);
    float st = (temp.hi - temp.lo) > 30 ? 10 : 5;
    ylabels(temp, temp.lo, temp.hi, st, "\xB0", false, C_RED);
    series(temp, fc, &FcHour::Td, C_GREEN, 2);
    series(temp, fc, &FcHour::feels, C_RED, 2, true);
    series(temp, fc, &FcHour::T, C_RED, 4);
    for (int d = 0; d < FC_DAYS; ++d) {  // label each day's daytime high
      int best = d * 24 + 9;
      for (int h = d * 24 + 9; h < d * 24 + 22; ++h)
        if (fc.h[h].T > fc.h[best].T) best = h;
      c.text((int)temp.X(best + 0.5f), (int)temp.Y(fc.h[best].T) - 10,
             String((int)lroundf(fc.h[best].T)), F10, C_RED, A_CENTER);
    }
  }

  // ---- rain ----
  {
    float a, mx;
    minmax(fc, &FcHour::mm, a, mx);
    rain.hi = max(3.0f, ceilf(mx));
    float st = rain.hi > 6 ? 2 : 1;
    ylabels(rain, 0, rain.hi, st, "", false, C_BLUE);
    ylabels(rain, 0, 100, 50, "%", true, C_BLUE, 0, 100);
    for (int h = 0; h < FC_HOURS; ++h) {
      float v = fc.h[h].mm;
      if (v > 0.03f) {
        int xa = (int)rain.X(h) + 1, xb = (int)rain.X(h + 1) - 1;
        int ya = (int)rain.Y(min(v, rain.hi));
        c.fillRect(xa, ya, max(1, xb - xa), rain.y1 - ya, C_BLUE);
      }
    }
    series(rain, fc, &FcHour::pop, C_BLUE, 2, false, 0, 110);
  }

  // ---- wind ----
  {
    float a, mx;
    minmax(fc, &FcHour::gust, a, mx);
    const int band = 58;  // direction arrows live above the plot
    Chart w2{&c, wind.x0, wind.y0 + band, wind.x1, wind.y1, 0, max(60.0f, ceilf(mx / 20.0f) * 20.0f)};
    ylabels(w2, 0, w2.hi - 20, 20, "", false, C_BLACK);
    hgrid(w2, 20, w2.hi - 20, 20);
    for (int h = 0; h < FC_HOURS; ++h)
      if (fc.h[h].gust > 50) {
        int xa = (int)w2.X(h), xb = (int)w2.X(h + 1);
        int ya = (int)w2.Y(fc.h[h].gust);
        c.fillRect(xa, ya, max(1, xb - xa), w2.y1 - ya, C_YELLOW);
      }
    for (int h = 0; h < FC_HOURS; ++h)
      c.fillRect((int)w2.X(h + 0.5f), (int)w2.Y(fc.h[h].gust), 2, 2, C_BLACK);
    series(w2, fc, &FcHour::spd, C_BLACK, 3);
    for (int h = 3; h < FC_HOURS; h += 6)
      c.windArrow(wind.X(h), wind.y0 + 44, fc.h[h].dir, 22, fc.h[h].spd > 30 ? C_RED : C_BLACK, 2);
  }

  // ---- humidity + pressure ----
  float plo, phi;
  {
    float mn, mx;
    minmax(fc, &FcHour::pr, mn, mx);
    plo = floorf((mn - 5) / 5.0f) * 5.0f;
    phi = ceilf((mx + 5) / 5.0f) * 5.0f;
    hgrid(hum, 25, 75, 25);
    ylabels(hum, 0, 100, 50, "%", false, C_GREEN);
    float st = (phi - plo) > 30 ? 10 : 5;
    ylabels(hum, plo + st, phi - st, st, "", true, C_BLACK, plo, phi);
    series(hum, fc, &FcHour::rh, C_GREEN, 3);
    series(hum, fc, &FcHour::pr, C_BLACK, 3, false, plo, phi);
  }

  // ---- titles + legends last, so lines never cross them ----
  const LegItem lt[] = {{"Temp", C_RED, L_LINE}, {"Feels like", C_RED, L_DASH}, {"Dew point", C_GREEN, L_LINE}};
  label(temp, "TEMPERATURE \xB0" "C", lt, 3);
  const LegItem lr[] = {{"mm / hr", C_BLUE, L_BAR}, {"Chance %", C_BLUE, L_LINE}};
  label(rain, "RAIN", lr, 2);
  const LegItem lw[] = {{"Speed", C_BLACK, L_LINE}, {"Gust", C_BLACK, L_DOT}, {"Gust > 50", C_YELLOW, L_BAR}};
  label(wind, "WIND km/h", lw, 3);
  const LegItem lh[] = {{"Humidity %", C_GREEN, L_LINE}, {"Pressure hPa", C_BLACK, L_LINE}};
  label(hum, "HUMIDITY & PRESSURE", lh, 2);

  // ---- time axis ----
  const int ay = y - gap + 6;
  for (int d = 0; d < FC_DAYS; ++d) {
    for (int hh = 6; hh <= 18; hh += 6) {
      int x = (int)hum.X(d * 24 + hh);
      c.vline(x, ay - 6, ay, C_BLACK);
      if (hh == 12) c.text(x, ay + 18, "12", F8, C_BLACK, A_CENTER);
    }
    tm t = localTm(fc.d[d].t + 12 * 3600);
    bool weekend = t.tm_wday == 0 || t.tm_wday == 6;
    c.text((int)hum.X(d * 24) + 4, ay + 18, DOW[t.tm_wday], F8, weekend ? C_RED : C_BLACK);
  }
}

void drawMessage(Canvas6 &c, const StatusInfo &st, const String &l1, const String &l2) {
  c.fillScreen(C_WHITE);
  statusBar(c, st);
  c.icon(800 - 80, 380, wi_cloud_down_160x160, 160, 160, C_RED);
  c.text(800, 620, l1, F22, C_BLACK, A_CENTER);
  if (l2.length()) c.text(800, 680, l2, F16, C_BLACK, A_CENTER);
}
