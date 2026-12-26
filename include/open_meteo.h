/* Open-Meteo hourly forecast for the outlook graph.
 *
 * Only the graph uses this. The daily forecast and the current conditions
 * come from Weather Underground (see client_utils.h).
 */
#ifndef __OPEN_METEO_H__
#define __OPEN_METEO_H__

#include "api_response.h"

// Fetch per-hour temperature and precipitation probability for LAT/LON into
// hourly[], starting at today's local midnight. Only dt, temp (Kelvin) and
// pop (0..1) are filled; unused entries get dt = 0.
//
// hourly[] is only modified on success, so the caller can preload it with
// fallback data. Returns HTTP_CODE_OK on success.
int getOpenMeteoHourly(owm_hourly_t *hourly, int count);

// Entry for the hour containing `now`, or hourly[0] if there isn't one.
const owm_hourly_t &hourlyAt(const owm_hourly_t *hourly, int count,
                             int64_t now);

#endif // __OPEN_METEO_H__
