/* Wi-Fi / location / station / API key setup portal for the 13.3" build.
 * Ported from the 7.5" underground build's setup_portal.cpp, with an
 * API key field added. See portal13.h for usage.
 *
 *  - SoftAP + DNSServer + WebServer (no WiFiManager).
 *  - The DNS server answers every lookup with the AP's own IP, which makes
 *    phones pop up their "sign in to network" view.
 *  - Settings go to NVS namespace CFG_CFG_NVS_NAMESPACE and are read back by
 *    loadSettings() on every boot.
 *  - Up to MAX_SAVED_LOCATIONS locations are remembered (keys loc0..locN,
 *    fields separated by 0x1F) so you can hop between places.
 */

#include "portal13.h"

#include <Arduino.h>
#include <DNSServer.h>
#include <Preferences.h>
#include <WebServer.h>
#include <WiFi.h>

#include "config13.h"
#include "settings13.h"

#define MAX_SAVED_LOCATIONS 6
#define MAX_SCANNED_NETWORKS 15
#define LOC_FIELD_SEP '\x1F' // unit separator - never appears in user input

static WebServer server(80);
static DNSServer dnsServer;
static bool shouldRestart = false;

// --- scanned WiFi networks (filled once at portal start) --------------------
struct ScannedNet {
  String ssid;
  int rssi;
  bool locked;
};
static ScannedNet scanned[MAX_SCANNED_NETWORKS];
static int scannedCount = 0;

// --- saved forecast locations ------------------------------------------------
struct SavedLoc {
  String city, lat, lon, station;
};

static String locKey(int i) { return "loc" + String(i); }

static int loadSavedLocations(SavedLoc *locs) {
  Preferences p;
  if (!p.begin(CFG_NVS_NAMESPACE, false))
    return 0;
  int n = 0;
  for (int i = 0; i < MAX_SAVED_LOCATIONS; ++i) {
    String s = p.getString(locKey(i).c_str(), "");
    if (s.isEmpty())
      continue;
    // parse "city\x1Flat\x1Flon\x1Fstation"
    int a = s.indexOf(LOC_FIELD_SEP);
    int b = (a < 0) ? -1 : s.indexOf(LOC_FIELD_SEP, a + 1);
    int c = (b < 0) ? -1 : s.indexOf(LOC_FIELD_SEP, b + 1);
    if (a < 0 || b < 0 || c < 0)
      continue; // malformed - skip
    locs[n].city    = s.substring(0, a);
    locs[n].lat     = s.substring(a + 1, b);
    locs[n].lon     = s.substring(b + 1, c);
    locs[n].station = s.substring(c + 1);
    ++n;
  }
  p.end();
  return n;
}

static void storeSavedLocations(const SavedLoc *locs, int n) {
  Preferences p;
  if (!p.begin(CFG_NVS_NAMESPACE, false))
    return;
  for (int i = 0; i < MAX_SAVED_LOCATIONS; ++i) {
    if (i < n) {
      String s = locs[i].city + String(LOC_FIELD_SEP) + locs[i].lat +
                 String(LOC_FIELD_SEP) + locs[i].lon +
                 String(LOC_FIELD_SEP) + locs[i].station;
      p.putString(locKey(i).c_str(), s);
    } else {
      p.remove(locKey(i).c_str());
    }
  }
  p.end();
}

/* Insert/refresh a location at the front of the saved list. Deduplicates on
 * station ID + city (case-insensitive); evicts the oldest entry when full.
 */
static void upsertSavedLocation(const SavedLoc &nl) {
  SavedLoc locs[MAX_SAVED_LOCATIONS];
  int n = loadSavedLocations(locs);

  String nlCity = nl.city;    nlCity.toLowerCase();
  String nlStat = nl.station; nlStat.toLowerCase();

  // remove any existing duplicate
  for (int i = 0; i < n; ++i) {
    String c = locs[i].city;    c.toLowerCase();
    String s = locs[i].station; s.toLowerCase();
    if (c == nlCity && s == nlStat) {
      for (int j = i; j < n - 1; ++j)
        locs[j] = locs[j + 1];
      --n;
      break;
    }
  }
  if (n >= MAX_SAVED_LOCATIONS)
    n = MAX_SAVED_LOCATIONS - 1; // drop the oldest (last) entry

  // shift down, insert at front
  for (int j = n; j > 0; --j)
    locs[j] = locs[j - 1];
  locs[0] = nl;
  storeSavedLocations(locs, n + 1);
}

/* After lat/lon were resolved from the station ID, copy them into the
 * matching saved-location slot so the portal shows them next time.
 */
void portalRememberCoords(const String &lat, const String &lon) {
  SavedLoc locs[MAX_SAVED_LOCATIONS];
  int n = loadSavedLocations(locs);
  for (int i = 0; i < n; ++i) {
    if (locs[i].city == cfg.city && locs[i].station == cfg.station) {
      locs[i].lat = lat;
      locs[i].lon = lon;
      storeSavedLocations(locs, n);
      break;
    }
  }
}

/* Minimal HTML escaping for values echoed back into the page */
static String htmlEscape(const String &in) {
  String out;
  out.reserve(in.length() + 8);
  for (unsigned int i = 0; i < in.length(); ++i) {
    char c = in[i];
    switch (c) {
      case '&':  out += F("&amp;");  break;
      case '<':  out += F("&lt;");   break;
      case '>':  out += F("&gt;");   break;
      case '"':  out += F("&quot;"); break;
      case '\'': out += F("&#39;");  break;
      default:   out += c;           break;
    }
  }
  return out;
}

/* Scan for nearby networks; keep the strongest instance of each SSID */
static void scanNetworks() {
  Serial.println("[setup] Scanning for WiFi networks...");
  int n = WiFi.scanNetworks();
  scannedCount = 0;
  for (int i = 0; i < n && scannedCount < MAX_SCANNED_NETWORKS; ++i) {
    String ssid = WiFi.SSID(i);
    if (ssid.isEmpty())
      continue;
    bool dup = false;
    for (int k = 0; k < scannedCount; ++k) {
      if (scanned[k].ssid == ssid) { // keep strongest (list is RSSI-sorted)
        dup = true;
        break;
      }
    }
    if (dup)
      continue;
    scanned[scannedCount].ssid = ssid;
    scanned[scannedCount].rssi = WiFi.RSSI(i);
    scanned[scannedCount].locked =
        (WiFi.encryptionType(i) != WIFI_AUTH_OPEN);
    ++scannedCount;
  }
  WiFi.scanDelete();
  Serial.printf("[setup] Found %d networks\n", scannedCount);
}

static String buildPage(const String &msg) {
  SavedLoc locs[MAX_SAVED_LOCATIONS];
  int nLocs = loadSavedLocations(locs);

  // which saved location matches the active config?
  int activeLoc = -1;
  for (int i = 0; i < nLocs; ++i) {
    if (locs[i].city == cfg.city && locs[i].station == cfg.station) {
      activeLoc = i;
      break;
    }
  }

  // does the current SSID appear in the scan?
  bool ssidInScan = false;
  for (int i = 0; i < scannedCount; ++i)
    if (scanned[i].ssid == cfg.ssid)
      ssidInScan = true;

  String page;
  page.reserve(7168);
  page += F(
    "<!DOCTYPE html><html><head>"
    "<meta charset='utf-8'>"
    "<meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<title>Forecast Display Setup</title>"
    "<style>"
    "body{font-family:-apple-system,Roboto,sans-serif;background:#111;"
      "color:#eee;margin:0;padding:16px}"
    "h1{font-size:1.3em}h2{font-size:1em;color:#8bc;margin:24px 0 6px}"
    ".card{max-width:420px;margin:0 auto}"
    "label{display:block;margin:10px 0 2px;font-size:.9em;color:#aaa}"
    "input[type=text],input[type=password],input[type=number]{width:100%;"
      "box-sizing:border-box;padding:10px;border-radius:6px;"
      "border:1px solid #444;background:#222;color:#eee;font-size:1em}"
    "input.caps{text-transform:uppercase}"
    ".opt{display:flex;align-items:center;background:#1c1c1c;margin:4px 0;"
      "padding:10px;border:1px solid #333;border-radius:6px}"
    ".opt label{display:flex;flex:1;align-items:center;margin:0;color:#eee;"
      "font-size:1em;gap:10px}"
    ".opt .sig{margin-left:auto;color:#789;font-size:.8em}"
    ".opt a.del{color:#c66;text-decoration:none;padding:2px 4px 2px 14px;"
      "font-size:1.1em}"
    "#othbox,#newloc{margin-left:4px;padding-left:10px;border-left:2px solid #345}"
    "button{width:100%;margin-top:20px;padding:12px;border:0;border-radius:6px;"
      "background:#2a7;color:#fff;font-size:1.1em}"
    "button.danger{background:#a33;margin-top:10px}"
    ".msg{background:#243;border:1px solid #2a7;padding:10px;border-radius:6px;"
      "margin-bottom:12px}"
    ".hint{font-size:.75em;color:#888;margin-top:2px}"
    "</style></head><body><div class='card'>"
    "<h1>Forecast Display Setup</h1>");

  if (!msg.isEmpty())
    page += "<div class='msg'>" + msg + "</div>";

  // ---------------- WiFi section ----------------
  page += F("<form method='POST' action='/save'>"
            "<h2>WiFi network</h2>");
  for (int i = 0; i < scannedCount; ++i) {
    String esc = htmlEscape(scanned[i].ssid);
    page += F("<div class='opt'><label><input type='radio' name='ssid' value='");
    page += esc;
    page += "'";
    if (ssidInScan && scanned[i].ssid == cfg.ssid)
      page += F(" checked");
    page += "> " + esc;
    if (scanned[i].locked)
      page += F(" &#128274;");
    page += F("</label></div>");
  }
  page += F("<div class='opt'><label>"
            "<input type='radio' name='ssid' value='__other__'");
  if (!ssidInScan)
    page += F(" checked");
  page += F("> Other network&hellip;</label></div>"
            "<div id='othbox'>"
            "<label>Network name (SSID)</label>"
            "<input type='text' name='ssid_other' value='");
  page += ssidInScan ? String("") : htmlEscape(cfg.ssid);
  page += F("'></div>"
            "<label>Password</label>"
            "<input type='password' name='pass' "
            "placeholder='(leave blank to keep current)'>");

  // ---------------- Location section ----------------
  page += F("<h2>Weather location</h2>");
  for (int i = 0; i < nLocs; ++i) {
    page += F("<div class='opt'><label>"
              "<input type='radio' name='loc' value='");
    page += String(i);
    page += "'";
    if (i == activeLoc)
      page += F(" checked");
    page += "> " + htmlEscape(locs[i].city);
    page += F("<span class='sig'>");
    page += htmlEscape(locs[i].station);
    page += F("</span></label><a class='del' href='/delloc?i=");
    page += String(i);
    page += F("' title='Remove'>&#10005;</a></div>");
  }
  page += F("<div class='opt'><label>"
            "<input type='radio' name='loc' value='new'");
  if (activeLoc < 0)
    page += F(" checked");
  page += F("> New location&hellip;</label></div>"
            "<div id='newloc'>"
            "<label>City name (shown on display)</label>"
            "<input type='text' name='city' value='");
  page += (activeLoc < 0) ? htmlEscape(cfg.city) : String("");
  // NOTE: lat/lon use type='number' step='any' (NOT inputmode='decimal'):
  // on iPhone the decimal keypad has no minus key, while type='number'
  // brings up the numbers-and-punctuation layout with both '.' and '-'.
  page += F("'><label>Latitude (negative for south)</label>"
            "<input type='number' step='any' min='-90' max='90' "
            "name='lat' autocomplete='off' value='");
  page += (activeLoc < 0) ? htmlEscape(cfg.lat) : String("");
  page += F("'><label>Longitude (negative for west)</label>"
            "<input type='number' step='any' min='-180' max='180' "
            "name='lon' autocomplete='off' value='");
  page += (activeLoc < 0) ? htmlEscape(cfg.lon) : String("");
  page += F("'><div class='hint'>Leave both blank to auto-detect the "
            "coordinates from the station ID on the first refresh "
            "(or find them at latlong.net)</div>"
            "<label>Weather Underground station ID</label>"
            "<input type='text' name='station' class='caps' "
            "autocapitalize='characters' autocorrect='off' "
            "spellcheck='false' autocomplete='off' value='");
  page += (activeLoc < 0) ? htmlEscape(cfg.station) : String("");
  page += F("'><div class='hint'>Find a nearby station at "
            "wunderground.com/wundermap</div></div>"
            "<h2>Weather Underground API key</h2>"
            "<label>API key</label>"
            "<input type='text' name='wukey' autocapitalize='off' "
            "autocorrect='off' spellcheck='false' autocomplete='off' "
            "placeholder='");
  page += cfg.wuKey.isEmpty() ? String("(none set)")
                              : String("(saved, ending ") +
                                    htmlEscape(cfg.wuKey.substring(
                                        max(0, (int)cfg.wuKey.length() - 4))) +
                                    ") leave blank to keep";
  page += F("'><div class='hint'>Only needed to look up the coordinates "
            "from the station ID when latitude/longitude are left blank. "
            "The forecast itself comes from Open-Meteo and needs no key."
            "</div>"
            "<button type='submit'>Save &amp; restart</button>"
            "</form>"
            "<form method='POST' action='/reset'>"
            "<button class='danger' type='submit'>"
            "Clear all saved settings (use firmware defaults)</button>"
            "</form>"
            "<script>"
            "function upd(){"
            "var s=document.querySelector(\"input[name=ssid]:checked\");"
            "document.getElementById('othbox').style.display="
              "(s&&s.value=='__other__')?'block':'none';"
            "var l=document.querySelector(\"input[name=loc]:checked\");"
            "document.getElementById('newloc').style.display="
              "(l&&l.value=='new')?'block':'none';}"
            "document.querySelectorAll('input[type=radio]')"
            ".forEach(function(r){r.onchange=upd});upd();"
            "</script>"
            "</div></body></html>");
  return page;
}

static void handleRoot() {
  server.send(200, "text/html", buildPage(""));
}

static void sendRestartPage(const String &detail) {
  String page = F(
    "<!DOCTYPE html><html><head><meta charset='utf-8'>"
    "<meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<style>body{font-family:sans-serif;background:#111;color:#eee;"
    "text-align:center;padding-top:60px}</style></head><body>"
    "<h1>&#10003; Saved</h1><p>");
  page += detail;
  page += F("</p><p>The device is restarting and will connect to your "
            "WiFi network. You can close this page.</p></body></html>");
  server.send(200, "text/html", page);
}

static void handleSave() {
  // --- WiFi ---
  String ssid = server.arg("ssid");
  if (ssid == "__other__")
    ssid = server.arg("ssid_other");
  ssid.trim();
  String pass = server.arg("pass"); // may legitimately contain spaces
  String wukey = server.arg("wukey");
  wukey.trim();

  // --- Location: saved slot or new entry ---
  SavedLoc sel;
  String locArg = server.arg("loc");
  if (locArg == "new") {
    sel.city    = server.arg("city");    sel.city.trim();
    sel.lat     = server.arg("lat");     sel.lat.trim();
    sel.lon     = server.arg("lon");     sel.lon.trim();
    sel.station = server.arg("station"); sel.station.trim();
    sel.station.toUpperCase(); // WU station IDs are upper-case
  } else {
    SavedLoc locs[MAX_SAVED_LOCATIONS];
    int n = loadSavedLocations(locs);
    int idx = locArg.toInt();
    if (locArg.isEmpty() || idx < 0 || idx >= n) {
      server.send(400, "text/html",
                  buildPage("&#9888; Please choose a location."));
      return;
    }
    sel = locs[idx];
  }

  // --- Validation ---
  // Blank lat+lon = auto-detect from the station ID on the next refresh
  String err;
  bool autoCoords = sel.lat.isEmpty() && sel.lon.isEmpty();
  float latF = sel.lat.toFloat();
  float lonF = sel.lon.toFloat();
  if (ssid.isEmpty())
    err = "Network name cannot be empty.";
  else if (sel.city.isEmpty())
    err = "City name cannot be empty.";
  else if (autoCoords && sel.station.isEmpty())
    err = "Enter latitude and longitude, or a station ID to look them up.";
  else if (autoCoords && wukey.isEmpty() && cfg.wuKey.isEmpty())
    err = "Looking up coordinates from the station needs an API key "
          "(or enter latitude and longitude).";
  else if (!autoCoords && (sel.lat.isEmpty() || sel.lon.isEmpty()))
    err = "Enter both latitude and longitude, or leave both blank "
          "to auto-detect them from the station ID.";
  else if (!autoCoords && (latF < -90.0f || latF > 90.0f))
    err = "Latitude must be between -90 and 90.";
  else if (!autoCoords && (lonF < -180.0f || lonF > 180.0f))
    err = "Longitude must be between -180 and 180.";
  if (!err.isEmpty()) {
    server.send(400, "text/html", buildPage("&#9888; " + err));
    return;
  }

  // Blank password = keep whatever is currently in effect
  if (pass.isEmpty())
    pass = cfg.pass;

  // Did the forecast location actually change? (drives history reset)
  bool locChanged = (sel.station != cfg.station) || (sel.lat != cfg.lat) ||
                    (sel.lon != cfg.lon);

  (void)locChanged;
  Preferences p;
  p.begin(CFG_NVS_NAMESPACE, false);
  p.putString("ssid", ssid);
  p.putString("pass", pass);
  p.putString("city", sel.city);
  p.putString("lat", sel.lat);
  p.putString("lon", sel.lon);
  p.putString("station", sel.station);
  if (!wukey.isEmpty()) p.putString("wukey", wukey);
  p.end();

  // Remember this location for easy swapping later
  upsertSavedLocation(sel);

  Serial.printf("[setup] Saved: ssid='%s' city='%s' lat=%s lon=%s station=%s "
                "(locChanged=%d)\n",
                ssid.c_str(), sel.city.c_str(), sel.lat.c_str(),
                sel.lon.c_str(), sel.station.c_str(), (int)locChanged);

  sendRestartPage("WiFi network <b>" + htmlEscape(ssid) +
                  "</b>, location <b>" + htmlEscape(sel.city) + "</b>.");
  shouldRestart = true;
}

/* Remove one saved location (GET /delloc?i=N), then bounce back to the form */
static void handleDelLoc() {
  int idx = server.arg("i").toInt();
  SavedLoc locs[MAX_SAVED_LOCATIONS];
  int n = loadSavedLocations(locs);
  if (idx >= 0 && idx < n) {
    for (int j = idx; j < n - 1; ++j)
      locs[j] = locs[j + 1];
    storeSavedLocations(locs, n - 1);
    Serial.printf("[setup] Removed saved location %d\n", idx);
  }
  server.sendHeader("Location", "/", true);
  server.send(302, "text/plain", "");
}

static void handleReset() {
  Preferences p;
  p.begin(CFG_NVS_NAMESPACE, false);
  p.remove("ssid");
  p.remove("pass");
  p.remove("city");
  p.remove("lat");
  p.remove("lon");
  p.remove("station");
  p.remove("wukey");
  for (int i = 0; i < MAX_SAVED_LOCATIONS; ++i)
    p.remove(locKey(i).c_str());
  p.end();
  Serial.println("[setup] Cleared saved settings; firmware defaults restored");
  sendRestartPage("Saved settings cleared &mdash; the values compiled into "
                  "the firmware (secrets.h) will be used.");
  shouldRestart = true;
}

/* Captive-portal catch-all: redirect any unknown URL (connectivity checks
 * like /generate_204, /hotspot-detect.html, etc.) to the setup page.
 */
static void handleNotFound() {
  server.sendHeader("Location",
                    "http://" + WiFi.softAPIP().toString() + "/", true);
  server.send(302, "text/plain", "");
}

bool runSetupPortal() {
  Serial.println("[setup] Starting setup portal");

  // Scan in STA mode first (gives better results), then switch to AP
  WiFi.mode(WIFI_STA);
  scanNetworks();
  WiFi.mode(WIFI_AP);
  WiFi.softAP(SETUP_AP_SSID); // open network - devices join without password
  delay(100);
  IPAddress apIP = WiFi.softAPIP();
  Serial.println("[setup] AP '" SETUP_AP_SSID "' up, IP: " + apIP.toString());

  dnsServer.setErrorReplyCode(DNSReplyCode::NoError);
  dnsServer.start(53, "*", apIP);

  server.on("/", HTTP_GET, handleRoot);
  server.on("/save", HTTP_POST, handleSave);
  server.on("/delloc", HTTP_GET, handleDelLoc);
  server.on("/reset", HTTP_POST, handleReset);
  server.onNotFound(handleNotFound);
  server.begin();

  unsigned long start = millis();
  while (millis() - start < SETUP_PORTAL_TIMEOUT_MS) {
    dnsServer.processNextRequest();
    server.handleClient();

    if (shouldRestart) {
      delay(1500); // let the confirmation page finish sending
      server.stop();
      dnsServer.stop();
      WiFi.softAPdisconnect(true);
      WiFi.mode(WIFI_OFF);
      Serial.println("[setup] Restarting to apply new settings");
      Serial.flush();
      ESP.restart();
    }
    delay(2);
  }

  // Timed out without a save
  Serial.println("[setup] Portal timed out, resuming normal operation");
  server.stop();
  dnsServer.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_OFF);
  return false;
}
