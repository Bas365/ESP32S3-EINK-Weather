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
// Graph plot edges: set in drawLayoutA() from the widest axis label so the
// side gutters are no wider than they need to be.
static int PX0 = X0 + 66, PX1 = X1 - 66;

static const GFXfont *F8 = &Montserrat_Regular_8pt8b;
static const GFXfont *F9 = &Montserrat_Regular_9pt8b;
static const GFXfont *F10 = &Montserrat_Regular_10pt8b;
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
  int x0, y0, x1, y1;  // box
  float lo, hi;
  int top;             // px under the box top where the scale max sits (title row)
  float X(float h) const { return x0 + h * (x1 - x0) / (float)FC_HOURS; }
  float Y(float v) const { return Y(v, lo, hi); }
  float Y(float v, float l, float u) const { return y1 - (v - l) * (y1 - (y0 + top)) / (u - l); }
};

static const int TITLE_H = 28;  // scale max sits on the line under the title row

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
  const int step = 4;  // night dot spacing (px)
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

// Axis value text: number (+ attached suffix such as the degree or % sign)
// in 9pt, then an optional unit word (mm, km/h, hPa) in 8pt.
static String numStr(float v, int decimals, const char *suffix) {
  char buf[16];
  if (decimals > 0)
    snprintf(buf, sizeof(buf), "%.*f%s", decimals, (double)v, suffix);
  else
    snprintf(buf, sizeof(buf), "%ld%s", lroundf(v), suffix);
  return String(buf);
}

static int axisLabelWidth(Canvas6 &c, float v, int decimals, const char *suffix, const char *unit) {
  int w = c.textWidth(numStr(v, decimals, suffix), F9);
  if (unit && *unit) w += 4 + c.textWidth(unit, F8);
  return w;
}

static void ylabels(const Chart &ch, float from, float to, float step, const char *suffix, bool right,
                    uint16_t col, float lo = NAN, float hi = NAN, const char *unit = "", int decimals = 0) {
  float l = isnan(lo) ? ch.lo : lo, u = isnan(hi) ? ch.hi : hi;
  Canvas6 &c = *ch.c;
  for (float v = from; v <= to + step * 0.01f; v += step) {
    int y = (int)ch.Y(v, l, u);
    String n = numStr(v, decimals, suffix);
    int w = axisLabelWidth(c, v, decimals, suffix, unit);
    int x = right ? ch.x1 + 7 : ch.x0 - 7 - w;
    c.text(x, y + 5, n, F9, col, A_LEFT);
    if (unit && *unit) c.text(x + c.textWidth(n, F9) + 4, y + 5, unit, F8, col, A_LEFT);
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
  c.text(X0 + 6, base, st.city, F18, C_BLACK);
  if (st.station.length()) {
    // station ID smaller, right of the city (as on the 7.5" underground build)
    int x = X0 + 6 + c.textWidth(st.city, F18) + 18;
    c.text(x, base, st.station, F12, C_BLACK);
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

  // ---- scales first, so the side gutters can be sized to the labels ----
  float a, b, mn, mx;
  // temperature
  mn = 1e9; mx = -1e9;
  minmax(fc, &FcHour::T, a, b); mn = min(mn, a); mx = max(mx, b);
  minmax(fc, &FcHour::feels, a, b); mn = min(mn, a); mx = max(mx, b);
  minmax(fc, &FcHour::Td, a, b); mn = min(mn, a); mx = max(mx, b);
  float tlo = floorf(mn / 5.0f) * 5.0f, thi = ceilf(mx / 5.0f) * 5.0f;
  if (thi - tlo < 15) thi = tlo + 15;
  float tstep = (thi - tlo) > 30 ? 10 : 5;
  // rain: 4 intervals so the mm gridlines line up with 0/25/50/75/100 % chance
  minmax(fc, &FcHour::mm, a, mx);
  static const float RSTEPS[] = {0.25f, 0.5f, 1, 2, 5, 10};
  float rstep = 10;
  for (float s : RSTEPS)
    if (4 * s >= mx) { rstep = s; break; }
  float rhi = 4 * rstep;
  int rdec = rstep < 0.5f ? 2 : (rstep < 1 ? 1 : 0);
  // wind speed
  minmax(fc, &FcHour::spd, a, mx);
  float wstep = mx > 60 ? 20 : 10;
  float whi = max(40.0f, ceilf(mx / wstep) * wstep);
  // pressure: 4 intervals on 5 hPa multiples, shared with humidity 0-100 %
  minmax(fc, &FcHour::pr, mn, mx);
  float plo = floorf((mn - 2) / 5.0f) * 5.0f;
  float pstep = max(5.0f, ceilf((mx + 2 - plo) / 4.0f / 5.0f) * 5.0f);
  float phi = plo + 4 * pstep;

  int lw = 0;
  for (float v = tlo; v <= thi; v += tstep) lw = max(lw, axisLabelWidth(c, v, 0, "\xB0", ""));
  lw = max(lw, axisLabelWidth(c, rhi, rdec, "", ""));
  lw = max(lw, axisLabelWidth(c, whi, 0, "", ""));
  lw = max(lw, axisLabelWidth(c, phi, 0, "", ""));
  int rw = axisLabelWidth(c, 100, 0, "", "");
  PX0 = X0 + lw + 10;
  PX1 = X1 - rw - 10;
  const float DW = (PX1 - PX0) / (float)FC_DAYS;

  // ---- day header strip: columns line up with the graph day dividers ----
  const int hy0 = BODY_Y + 4, hy1 = BODY_Y + 196;
  for (int d = 0; d < FC_DAYS; ++d) {
    const FcDay &dy = fc.d[d];
    int x = (int)(PX0 + d * DW), cx = (int)(x + DW / 2);
    if (d) c.vline(x, hy0 + 8, hy1 - 1, C_BLACK);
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
    c.text(cx, hy0 + 188, w, F9, C_BLACK, A_CENTER);
  }
  c.hline(X0, X1, hy1, C_BLACK, 2);

  // ---- panel positions ----
  const int gap = 12;
  int y = hy1 + 14;
  Chart temp{&c, PX0, y, PX1, y + 268, tlo, thi, TITLE_H};
  y += 268 + gap;
  Chart rain{&c, PX0, y, PX1, y + 170, 0, rhi, TITLE_H};
  y += 170 + gap;
  Chart wind{&c, PX0, y, PX1, y + 210, 0, whi, TITLE_H};
  y += 210 + gap;
  Chart hum{&c, PX0, y, PX1, y + 172, 0, 100, TITLE_H};
  y += 172 + gap;

  Chart *all[] = {&temp, &rain, &wind, &hum};
  for (Chart *ch : all) {
    night(*ch, fc);
    frame(*ch, nowH);
  }

  // ---- temperature ----
  hgrid(temp, temp.lo + tstep, temp.hi, tstep);
  ylabels(temp, temp.lo, temp.hi, tstep, "\xB0", false, C_RED);
  series(temp, fc, &FcHour::Td, C_GREEN, 2);
  series(temp, fc, &FcHour::feels, C_RED, 2, true);
  series(temp, fc, &FcHour::T, C_RED, 4);

  // ---- rain ----
  hgrid(rain, rstep, rhi, rstep);
  ylabels(rain, 0, rhi, rstep, "", false, C_BLUE, NAN, NAN, "", rdec);
  ylabels(rain, 0, 100, 25, "", true, C_BLUE, 0, 100);
  for (int h = 0; h < FC_HOURS; ++h) {
    float v = fc.h[h].mm;
    if (v > 0.03f) {
      int xa = (int)rain.X(h) + 1, xb = (int)rain.X(h + 1) - 1;
      int ya = (int)rain.Y(min(v, rhi));
      c.fillRect(xa, ya, max(1, xb - xa), rain.y1 - ya, C_BLUE);
    }
  }
  series(rain, fc, &FcHour::pop, C_BLUE, 2, true, 0, 100);

  // ---- wind (speed only) ----
  {
    const int band = 58;  // title + direction arrows live above the plot
    Chart w2{&c, wind.x0, wind.y0, wind.x1, wind.y1, 0, whi, band};
    ylabels(w2, 0, whi, wstep, "", false, C_BLACK);
    hgrid(w2, wstep, whi, wstep);
    series(w2, fc, &FcHour::spd, C_BLACK, 3);
    for (int h = 3; h < FC_HOURS; h += 6)
      c.windArrow(wind.X(h), wind.y0 + 42, fc.h[h].dir, 22, C_BLACK, 2);
  }

  // ---- pressure (left) + humidity (right), sharing the same 5 gridlines ----
  hgrid(hum, 25, 100, 25);
  ylabels(hum, plo, phi, pstep, "", false, C_BLACK, plo, phi);
  ylabels(hum, 0, 100, 25, "", true, C_GREEN);
  series(hum, fc, &FcHour::rh, C_GREEN, 3, true);
  series(hum, fc, &FcHour::pr, C_BLACK, 3, false, plo, phi);

  // ---- titles + legends last, so lines never cross them ----
  const LegItem lt[] = {{"Temp", C_RED, L_LINE}, {"Feels like", C_RED, L_DASH}, {"Dew point", C_GREEN, L_LINE}};
  label(temp, "TEMPERATURE \xB0" "C", lt, 3);
  const LegItem lr[] = {{"mm/h", C_BLUE, L_BAR}, {"Chance %", C_BLUE, L_DASH}};
  label(rain, "RAIN mm", lr, 2);
  const LegItem lwd[] = {{"Speed", C_BLACK, L_LINE}};
  label(wind, "WIND km/h", lwd, 1);
  const LegItem lh[] = {{"Pressure", C_BLACK, L_LINE}, {"Humidity %", C_GREEN, L_DASH}};
  label(hum, "PRESSURE hPa & HUMIDITY", lh, 2);

  // ---- time axis: hour numbers only ----
  const int ay = y - gap + 6;
  for (int h = 0; h <= FC_HOURS; h += 6) {
    int x = (int)hum.X(h);
    if (h > 0 && h < FC_HOURS) c.vline(x, ay - 6, ay, C_BLACK);
    if (h == 0 || h == FC_HOURS) continue;  // no "00" at either end
    int hh = h % 24;
    char buf[4];
    snprintf(buf, sizeof(buf), "%02d", hh);
    Align al = h == FC_HOURS ? A_RIGHT : A_CENTER;
    c.text(h == FC_HOURS ? x + 1 : x, ay + 18, buf, F8, C_BLACK, al);
  }
}

void drawMessage(Canvas6 &c, const StatusInfo &st, const String &l1, const String &l2) {
  c.fillScreen(C_WHITE);
  statusBar(c, st);
  c.icon(800 - 80, 380, wi_cloud_down_160x160, 160, 160, C_RED);
  c.text(800, 620, l1, F22, C_BLACK, A_CENTER);
  if (l2.length()) c.text(800, 680, l2, F16, C_BLACK, A_CENTER);
}

void drawSetupScreen(Canvas6 &c, const StatusInfo &st, const char *apName, unsigned long timeoutMin) {
  c.fillScreen(C_WHITE);
  statusBar(c, st);
  const int x = 220;
  c.text(x, 260, "Setup mode", &Montserrat_Regular_26pt8b, C_BLACK);
  c.hline(x, 1600 - x, 290, C_RED, 4);
  c.text(x, 380, "1.  On your phone, join the Wi-Fi network:", F18, C_BLACK);
  c.text(x + 60, 450, apName, F22, C_BLUE);
  c.text(x, 560, "2.  A setup page should open by itself.", F18, C_BLACK);
  c.text(x + 60, 620, "If it doesn't, browse to  http://192.168.4.1", F16, C_BLACK);
  c.text(x, 730, "3.  Set the Wi-Fi, location, station ID and API key,", F18, C_BLACK);
  c.text(x + 60, 790, "then tap Save & restart.", F18, C_BLACK);
  c.text(x, 920, String("Leaves setup after ") + String((int)timeoutMin) +
                     " minutes without saving and carries on as before.",
         F12, C_BLACK);
}
