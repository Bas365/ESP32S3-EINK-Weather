/* Per-day hourly temp/precip history for the outlook graph.
 * Stores one reading per hour of the current local day in NVS so the graph
 * can show actual readings for elapsed hours plus the forecast for the rest
 * of the day. Resets automatically when the calendar day changes.
 */
#ifndef __HISTORY_H__
#define __HISTORY_H__

#include <time.h>
#include "api_response.h"

// Load today's record from NVS, store the current reading into this hour's
// slot, and persist. Resets the record when the day changes.
//   currentTempK   - current temperature in Kelvin (owm current.temp)
//   currentPopPct  - current precip probability in percent (0..100)
//   dailyMaxTempK  - today's forecast high in Kelvin (owm daily[0].temp.max)
//   nowLocal       - current local time
void historyUpdate(float currentTempK, float currentPopPct,
                   float dailyMaxTempK, const tm &nowLocal);

// Queue a backfill reading (from the WU PWS hourly-history API) for an hour
// of today. Applied by the next historyUpdate() call, and only to hours that
// don't already have a recorded reading. Fills the gap left by overnight
// deep sleep (BED_TIME..WAKE_TIME) so the graph is continuous from 00:00.
void historyBackfill(int hour, float tempK);

// Store the forecast precipitation probabilities for today and tomorrow in
// NVS. Called every refresh; the record survives overnight deep sleep so
// backfilled pre-wake hours (which have station temps but no live pop) can
// show the precip chance that was forecast for them the evening before.
// Handles both per-hour data (hourly endpoint) and 12-hour daypart buckets
// (free-key fallback; the bucket's pop is spread across its covered hours).
void historyStoreForecastPops(const owm_hourly_t *hourly, int count,
                              const tm &nowLocal);

// Accessors for the in-RAM record populated by historyUpdate().
bool  historyHas(int hour);       // true if hour (0..23) has a recorded reading
float historyTempK(int hour);     // recorded temperature in Kelvin
int   historyPop(int hour);       // recorded precip probability in percent
float historyDayMaxTempK();       // running maximum high temp seen today in Kelvin

#endif // __HISTORY_H__
