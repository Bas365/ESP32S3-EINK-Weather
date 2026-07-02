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

// Forecast precip probabilities for today [0] and tomorrow [1], persisted in
// NVS so they survive overnight deep sleep. See historyStoreForecastPops().
struct ForecastPops {
  int32_t  dayKey[2];
  uint32_t filled[2];   // bit per hour
  uint8_t  pop[2][24];  // percent 0..100
};
static const char *FCPOP_KEY = "fcpop";

void historyStoreForecastPops(const owm_hourly_t *hourly, int count,
                              const tm &nowLocal) {
  Preferences p;
  p.begin(NVS_NAMESPACE, false);

  ForecastPops old;
  bool haveOld = false;
  if (p.getBytesLength(FCPOP_KEY) == sizeof(ForecastPops)) {
    p.getBytes(FCPOP_KEY, &old, sizeof(old));
    haveOld = true;
  }

  int32_t todayKey = dayKeyOf(nowLocal);
  tm tmCopy = nowLocal;
  time_t tomoT = mktime(&tmCopy) + 24 * 3600;
  tm tomoTm = *localtime(&tomoT);
  int32_t tomoKey = dayKeyOf(tomoTm);

  // New record for {today, tomorrow}; carry over previously stored hours for
  // matching days (e.g. at 6am the fresh forecast no longer covers 00-05, so
  // last night's stored values for those hours must survive).
  ForecastPops nf;
  memset(&nf, 0, sizeof(nf));
  nf.dayKey[0] = todayKey;
  nf.dayKey[1] = tomoKey;
  if (haveOld) {
    for (int s = 0; s < 2; ++s)
      for (int os = 0; os < 2; ++os)
        if (old.dayKey[os] == nf.dayKey[s]) {
          nf.filled[s] = old.filled[os];
          memcpy(nf.pop[s], old.pop[os], 24);
        }
  }

  // Granularity: >2h between consecutive entries means 12-hour daypart
  // buckets (free-key fallback) rather than true hourly data.
  bool coarse = false;
  int64_t prev = 0;
  for (int i = 0; i < count && hourly[i].dt != 0; ++i) {
    if (prev != 0 && hourly[i].dt - prev > 2 * 3600) coarse = true;
    prev = hourly[i].dt;
  }

  auto setPop = [&nf](int32_t dk, int h, int pct) {
    if (h < 0 || h >= 24) return;
    for (int s = 0; s < 2; ++s)
      if (nf.dayKey[s] == dk) {
        nf.pop[s][h] = (uint8_t)pct;
        nf.filled[s] |= (1UL << h);
        return;
      }
  };

  for (int i = 0; i < count && hourly[i].dt != 0; ++i) {
    time_t ts = (time_t)hourly[i].dt;
    tm lt = *localtime(&ts);
    int pct = (int)lroundf(hourly[i].pop * 100.0f);
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;

    if (!coarse) {
      setPop(dayKeyOf(lt), lt.tm_hour, pct);
      continue;
    }
    // Daypart buckets (timestamps set by deserializeWUForecast):
    //   13:00 = daytime bucket, covers 07-18 local
    //   00:00 = night bucket, covers 19-23 of the previous day + 00-06
    if (lt.tm_hour >= 12) {
      for (int h = 7; h <= 18; ++h) setPop(dayKeyOf(lt), h, pct);
    } else {
      for (int h = 0; h <= 6; ++h) setPop(dayKeyOf(lt), h, pct);
      time_t pv = ts - 12 * 3600;
      tm pl = *localtime(&pv);
      for (int h = 19; h <= 23; ++h) setPop(dayKeyOf(pl), h, pct);
    }
  }

  p.putBytes(FCPOP_KEY, &nf, sizeof(nf));
  p.end();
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

  // Stored forecast pops for today (saved by historyStoreForecastPops on
  // earlier refreshes — including last night's, which covers pre-wake hours)
  ForecastPops fp;
  int fpSlot = -1;
  if (p.getBytesLength(FCPOP_KEY) == sizeof(ForecastPops)) {
    p.getBytes(FCPOP_KEY, &fp, sizeof(fp));
    for (int s = 0; s < 2; ++s)
      if (fp.dayKey[s] == today) fpSlot = s;
  }

  // Merge queued backfill readings into hours without a recorded reading.
  // Temps come from the station's history; pop comes from the forecast that
  // was stored for that hour (PWS history has no precip probability).
  for (int bh = 0; bh < 24; ++bh) {
    if ((g_bfFilled & (1UL << bh)) && !(g_hist.filled & (1UL << bh))) {
      g_hist.tempK10[bh] = g_bfTempK10[bh];
      g_hist.pop[bh] =
          (fpSlot >= 0 && (fp.filled[fpSlot] & (1UL << bh)))
              ? fp.pop[fpSlot][bh] : 0;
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
