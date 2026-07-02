/* Per-day hourly temp/precip history (see history.h). */
#include "history.h"
#include "config.h"
#include <Preferences.h>
#include <cmath>
#include <cstring>

static const char *HIST_KEY = "dayhist";

// Persisted record. NVS size checked on load — struct changes auto-reset it.
struct DayHistory {
  int32_t  dayKey;          // year * 1000 + yday (identifies the calendar day)
  uint32_t filled;          // bit per hour (0..23) set when a reading is stored
  int16_t  tempK10[24];     // temperature, Kelvin * 10
  uint8_t  pop[24];         // precip probability, 0..100
  int16_t  dayMaxTempK10;   // running max of daily[0].temp.max seen today * 10
};

static DayHistory g_hist;
static bool g_loaded = false;

// Pending backfill readings (from WU PWS hourly history), merged into g_hist
// by historyUpdate().
static int16_t  g_bfTempK10[24];
static uint32_t g_bfFilled = 0;

void historyBackfill(int hour, float tempK) {
  if (hour < 0 || hour >= 24) return;
  g_bfTempK10[hour] = (int16_t)lroundf(tempK * 10.0f);
  g_bfFilled |= (1UL << hour);
}

static int32_t dayKeyOf(const tm &t) {
  return (int32_t)t.tm_year * 1000 + t.tm_yday;
}

void historyUpdate(float currentTempK, float currentPopPct,
                   float dailyMaxTempK, const tm &nowLocal) {
  Preferences p;
  p.begin(NVS_NAMESPACE, false);

  size_t n = p.getBytesLength(HIST_KEY);
  bool ok = false;
  if (n == sizeof(DayHistory)) {
    p.getBytes(HIST_KEY, &g_hist, sizeof(g_hist));
    ok = true;
  }

  int32_t today = dayKeyOf(nowLocal);
  if (!ok || g_hist.dayKey != today) {
    memset(&g_hist, 0, sizeof(g_hist));
    g_hist.dayKey = today;
  }

  // Merge queued backfill readings into hours without a recorded reading
  for (int bh = 0; bh < 24; ++bh) {
    if ((g_bfFilled & (1UL << bh)) && !(g_hist.filled & (1UL << bh))) {
      g_hist.tempK10[bh] = g_bfTempK10[bh];
      g_hist.pop[bh] = 0; // PWS history has no precip probability
      g_hist.filled |= (1UL << bh);
    }
  }

  int h = nowLocal.tm_hour;
  if (h >= 0 && h < 24) {
    g_hist.tempK10[h] = (int16_t)lroundf(currentTempK * 10.0f);
    int pop = (int)lroundf(currentPopPct);
    if (pop < 0) pop = 0;
    if (pop > 100) pop = 100;
    g_hist.pop[h] = (uint8_t)pop;
    g_hist.filled |= (1UL << h);
  }

  // Keep the running maximum of today's forecast high
  int16_t newMax = (int16_t)lroundf(dailyMaxTempK * 10.0f);
  if (newMax > g_hist.dayMaxTempK10)
    g_hist.dayMaxTempK10 = newMax;

  p.putBytes(HIST_KEY, &g_hist, sizeof(g_hist));
  p.end();
  g_loaded = true;
}

bool historyHas(int hour) {
  return g_loaded && hour >= 0 && hour < 24 && (g_hist.filled & (1UL << hour));
}

float historyTempK(int hour) {
  if (hour < 0 || hour >= 24) return 0.0f;
  return g_hist.tempK10[hour] / 10.0f;
}

int historyPop(int hour) {
  if (hour < 0 || hour >= 24) return 0;
  return g_hist.pop[hour];
}

float historyDayMaxTempK() {
  return g_hist.dayMaxTempK10 / 10.0f;
}
