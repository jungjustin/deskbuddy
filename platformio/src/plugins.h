// =========================================================
// Deskbuddy plugins
//  - Home Assistant switches + sensors (Smart page)
//  - Spotify remote via HA incl. album cover + "play on" device picker (Music page)
//  - HA calendar (Calendar page + "Next event" home widget)
//  - light dimmer + color picker (hold a light tile), display brightness, touch calibration
//  - Firmware update over WiFi at /update
//
// Included from desk_buddy.ino after all drawing helpers. Configuration lives in
// NVS (Preferences) and is edited on the device web page at /smart, so the HA
// token never has to be put into source code.
// =========================================================
#pragma once

#include <HTTPUpdateServer.h>
#include <ESPmDNS.h>
#include <esp_ota_ops.h>
#include "esp32/rom/tjpgd.h"
#include "secrets.h"

static const int HA_SW_COUNT = 6;
static const int HA_SN_COUNT = 6;
static const int HA_CAL_COUNT = 3;
static const int HA_SRC_MAX = 24;
static const int CAL_MAX = 14;

struct HaItem {
  String id;          // entity_id, e.g. light.living_room
  String label;       // optional label from settings
  String name;        // friendly_name from HA
  String state;
  String unit;
  int bri = -1;       // light brightness 0..255
  bool canColor = false;   // supports hs/xy/rgb*
  bool canTemp = false;    // supports color_temp
  String colorMode;
  float hue = NAN;         // 0..360
  float sat = NAN;         // 0..100
  int kelvin = -1;
  int kMin = 2000;
  int kMax = 6500;
  bool known = false;
  unsigned long nextMs = 0;
  unsigned long flashUntil = 0;
};

struct HaMedia {
  String id;
  String state;
  String title;
  String artist;
  String app;
  String picture;     // entity_picture (relative proxy URL)
  String source;      // current Spotify device
  String sources[HA_SRC_MAX];
  int sourceCount = 0;
  float vol = NAN;
  float pos = NAN;
  float dur = NAN;
  time_t posAt = 0;
  bool known = false;
  unsigned long nextMs = 0;
};

struct CalEvent {
  time_t start = 0;
  time_t end = 0;
  bool allDay = false;
  String title;
};

String haUrl = "";
String haToken = "";
HaItem haSw[HA_SW_COUNT];
HaItem haSn[HA_SN_COUNT];
HaMedia haMd;
String haCal[HA_CAL_COUNT];

CalEvent calEvents[CAL_MAX];
int calCount = 0;
bool calKnown = false;
String calError = "";
unsigned long calNextMs = 0;

bool smartShowSensors = false;
String haLastError = "";
unsigned long haErrorUntil = 0;
unsigned long haNextPollMs = 0;
bool haDataChanged = false;
bool mdnsStarted = false;

WiFiClientSecure haTls;
WiFiClient haPlain;
HTTPClient haHttp;
HTTPUpdateServer plUpdater;

TFT_eSprite sprPlug = TFT_eSprite(&tft);

// small helpers
static bool haConfigured() {
  return haUrl.length() > 0 && haToken.length() > 0;
}

static bool calConfigured() {
  if (!haConfigured()) return false;
  for (int i = 0; i < HA_CAL_COUNT; i++) if (haCal[i].length()) return true;
  return false;
}

static bool plTimeReached(unsigned long target) {
  return (long)(millis() - target) >= 0;
}

static String plDomain(const String& id) {
  int dot = id.indexOf('.');
  return dot > 0 ? id.substring(0, dot) : String("");
}

// UTF-8 -> printable ASCII (the built-in TFT fonts are ASCII only)
static String plAscii(const char* s) {
  static const char* LAT1 = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty";
  String out;
  if (!s) return out;
  const uint8_t* p = (const uint8_t*)s;
  while (*p) {
    uint8_t c = *p;
    if (c < 0x80) {
      if (c >= 32) out += (char)c;
      p++;
      continue;
    }
    if ((c == 0xC2 || c == 0xC3) && p[1]) {
      uint8_t cp = (uint8_t)(((c & 0x1F) << 6) | (p[1] & 0x3F));
      p += 2;
      switch (cp) {
        case 0xC4: out += "Ae"; break;
        case 0xD6: out += "Oe"; break;
        case 0xDC: out += "Ue"; break;
        case 0xE4: out += "ae"; break;
        case 0xF6: out += "oe"; break;
        case 0xFC: out += "ue"; break;
        case 0xDF: out += "ss"; break;
        case 0xB2: out += "2"; break;
        case 0xB3: out += "3"; break;
        case 0xB5: out += "u"; break;
        default:
          if (cp >= 0xC0) out += LAT1[cp - 0xC0];
          break;
      }
      continue;
    }
    if (c == 0xE2 && p[1] == 0x80 && p[2]) {
      uint8_t d = p[2];
      if (d == 0x93 || d == 0x94) out += '-';
      else if (d == 0x98 || d == 0x99) out += '\'';
      else if (d == 0x9C || d == 0x9D) out += '"';
      p += 3;
      continue;
    }
    int len = (c >= 0xF0) ? 4 : (c >= 0xE0) ? 3 : 2;
    for (int i = 0; i < len && *p; i++) p++;
  }
  out.trim();
  return out;
}

static String plFit(const String& s, int font, int maxW) {
  if (tft.textWidth(s, font) <= maxW) return s;
  String t = s;
  while (t.length() > 1 && tft.textWidth(t + "..", font) > maxW) t.remove(t.length() - 1);
  return t + "..";
}

// Greedy two-line word wrap (second line truncated)
static void plWrap2(const String& s, int font, int maxW, String& l1, String& l2) {
  l1 = "";
  l2 = "";
  if (tft.textWidth(s, font) <= maxW) { l1 = s; return; }
  int cut = -1;
  for (int i = 0; i < (int)s.length(); i++) {
    if (s[i] != ' ') continue;
    if (tft.textWidth(s.substring(0, i), font) <= maxW) cut = i;
    else break;
  }
  if (cut <= 0) { l1 = plFit(s, font, maxW); return; }
  l1 = s.substring(0, cut);
  l2 = plFit(s.substring(cut + 1), font, maxW);
}

static String plCap(const String& s) {
  if (s.length() == 0) return s;
  String t = s;
  t.replace("_", " ");
  t.setCharAt(0, toupper(t[0]));
  return t;
}

static String plMmss(float secs) {
  if (isnan(secs) || secs < 0) return "--:--";
  long t = (long)secs;
  char buf[12];
  if (t >= 3600) snprintf(buf, sizeof(buf), "%ld:%02ld:%02ld", t / 3600, (t / 60) % 60, t % 60);
  else snprintf(buf, sizeof(buf), "%ld:%02ld", t / 60, t % 60);
  return String(buf);
}

// "2025-01-01T12:00:00.123+00:00" -> epoch seconds (UTC)
static time_t plParseIsoUtc(const char* s) {
  if (!s) return 0;
  int Y, M, D, h, m;
  float sec;
  if (sscanf(s, "%d-%d-%dT%d:%d:%f", &Y, &M, &D, &h, &m, &sec) < 6) return 0;
  int offMin = 0;
  if (strlen(s) > 19) {
    const char* tz = s + 19;
    while (*tz && *tz != '+' && *tz != '-' && *tz != 'Z') tz++;
    if (*tz == '+' || *tz == '-') {
      int oh = 0, om = 0;
      sscanf(tz + 1, "%d:%d", &oh, &om);
      offMin = (oh * 60 + om) * (*tz == '-' ? -1 : 1);
    }
  }
  Y -= M <= 2;
  long era = (Y >= 0 ? Y : Y - 399) / 400;
  long yoe = Y - era * 400;
  long doy = (153 * (M + (M > 2 ? -3 : 9)) + 2) / 5 + D - 1;
  long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  long days = era * 146097 + doe - 719468;
  return (time_t)(days * 86400L + h * 3600L + m * 60L + (long)sec - offMin * 60L);
}

static String plUtcStamp(time_t t) {
  struct tm g;
  gmtime_r(&t, &g);
  char b[24];
  strftime(b, sizeof(b), "%Y-%m-%dT%H:%M:%SZ", &g);
  return String(b);
}

static void haSetError(int code) {
  if (code == 401) haLastError = "Token invalid";
  else if (code == 404) haLastError = "Not found";
  else if (code < 0) haLastError = "HA offline";
  else haLastError = String("HA error ") + String(code);
  haErrorUntil = millis() + 6000;
  haDataChanged = true;
}

// HTTP
// One TLS connection is kept open (keep-alive) so polling does not redo the handshake.
static void haDropConnection() {
  haHttp.end();
  haTls.stop();
  haPlain.stop();
}

// Sends a request. On code > 0 the response body is still unread on haHttp.
static int haOpen(const char* method, const String& url, const String& body, bool withAuth) {
  if (!wifiEnabled || WiFi.status() != WL_CONNECTED) return -101;

  bool https = url.startsWith("https://");
  int code = -102;

  for (int attempt = 0; attempt < 2; attempt++) {
    haHttp.setReuse(true);
    haHttp.setConnectTimeout(4000);
    haHttp.setTimeout(5000);
    bool ok = https ? haHttp.begin(haTls, url) : haHttp.begin(haPlain, url);
    if (!ok) return -103;

    if (withAuth) haHttp.addHeader("Authorization", String("Bearer ") + haToken);
    if (strcmp(method, "POST") == 0) {
      haHttp.addHeader("Content-Type", "application/json");
      code = haHttp.POST(body);
    } else {
      code = haHttp.GET();
    }
    if (code > 0) return code;

    // stale keep-alive connection -> drop it and try once more
    haDropConnection();
  }
  return code;
}

static int haRequest(const char* method, const String& path, const String& body, String* out) {
  if (!haConfigured()) return -100;
  int code = haOpen(method, haUrl + path, body, true);
  if (code <= 0) return code;
  String resp = haHttp.getString();
  if (out) *out = resp;
  haHttp.end();
  return code;
}

// GET + JSON parse straight from the socket (keeps RAM low for big responses)
static int haGetJson(const String& path, JsonDocument& filter, JsonDocument& doc) {
  if (!haConfigured()) return -100;
  int code = haOpen("GET", haUrl + path, "", true);
  if (code <= 0) return code;
  if (code != 200) {
    haHttp.getString();
    haHttp.end();
    return code;
  }

  DeserializationError err;
  if (haHttp.getSize() > 0) {
    WiFiClient* s = haHttp.getStreamPtr();
    err = deserializeJson(doc, *s, DeserializationOption::Filter(filter));
    unsigned long t0 = millis();
    while (s->available() && millis() - t0 < 500) s->read();
  } else {
    String body = haHttp.getString();
    err = deserializeJson(doc, body, DeserializationOption::Filter(filter));
  }

  if (err) {
    haDropConnection();
    return -200;
  }
  haHttp.end();
  return 200;
}

static int haCallService(const String& domain, const String& service, const String& jsonBody) {
  int code = haRequest("POST", "/api/services/" + domain + "/" + service, jsonBody, nullptr);
  if (code != 200) haSetError(code);
  return code;
}

static int haFetchState(const String& id, JsonDocument& doc) {
  JsonDocument filter;
  filter["state"] = true;
  JsonObject fa = filter["attributes"].to<JsonObject>();
  fa["friendly_name"] = true;
  fa["unit_of_measurement"] = true;
  fa["brightness"] = true;
  fa["supported_color_modes"] = true;
  fa["color_mode"] = true;
  fa["hs_color"] = true;
  fa["color_temp_kelvin"] = true;
  fa["min_color_temp_kelvin"] = true;
  fa["max_color_temp_kelvin"] = true;
  fa["media_title"] = true;
  fa["media_artist"] = true;
  fa["app_name"] = true;
  fa["volume_level"] = true;
  fa["media_position"] = true;
  fa["media_duration"] = true;
  fa["media_position_updated_at"] = true;
  fa["entity_picture"] = true;
  fa["source"] = true;
  fa["source_list"] = true;
  return haGetJson("/api/states/" + id, filter, doc);
}

static void haApplyItem(HaItem& it, JsonDocument& doc) {
  String st = doc["state"] | "";
  String nm = plAscii(doc["attributes"]["friendly_name"] | "");
  String un = plAscii(doc["attributes"]["unit_of_measurement"] | "");
  int bri = doc["attributes"]["brightness"] | -1;

  JsonObject at = doc["attributes"];
  bool canC = false, canT = false;
  for (JsonVariant m : at["supported_color_modes"].as<JsonArray>()) {
    const char* cm = m.as<const char*>();
    if (!cm) continue;
    if (!strcmp(cm, "hs") || !strcmp(cm, "xy") || !strcmp(cm, "rgb") || !strcmp(cm, "rgbw") || !strcmp(cm, "rgbww")) canC = true;
    if (!strcmp(cm, "color_temp")) canT = true;
  }
  String cmode = at["color_mode"] | "";
  float hue = at["hs_color"][0] | NAN;
  float sat = at["hs_color"][1] | NAN;
  int kel = at["color_temp_kelvin"] | -1;

  if (!it.known || st != it.state || nm != it.name || un != it.unit || bri != it.bri || cmode != it.colorMode ||
      kel != it.kelvin || !((hue == it.hue) || (isnan(hue) && isnan(it.hue))) || !((sat == it.sat) || (isnan(sat) && isnan(it.sat)))) {
    haDataChanged = true;
  }
  it.state = st;
  it.name = nm;
  it.unit = un;
  it.bri = bri;
  it.canColor = canC;
  it.canTemp = canT;
  it.colorMode = cmode;
  it.hue = hue;
  it.sat = sat;
  it.kelvin = kel;
  it.kMin = at["min_color_temp_kelvin"] | 2000;
  it.kMax = at["max_color_temp_kelvin"] | 6500;
  if (it.kMax <= it.kMin) { it.kMin = 2000; it.kMax = 6500; }
  it.known = true;
}

static void haApplyMedia(JsonDocument& doc) {
  JsonObject a = doc["attributes"];
  String st = doc["state"] | "";
  String title = plAscii(a["media_title"] | "");
  String artist = plAscii(a["media_artist"] | "");
  String app = plAscii(a["app_name"] | "");
  String pic = a["entity_picture"] | "";
  String src = a["source"] | "";
  float vol = a["volume_level"] | NAN;

  if (!haMd.known || st != haMd.state || title != haMd.title || artist != haMd.artist || app != haMd.app ||
      pic != haMd.picture || src != haMd.source || !(vol == haMd.vol || (isnan(vol) && isnan(haMd.vol)))) {
    haDataChanged = true;
  }

  haMd.state = st;
  haMd.title = title;
  haMd.artist = artist;
  haMd.app = app;
  haMd.picture = pic;
  haMd.source = src;
  haMd.vol = vol;
  haMd.pos = a["media_position"] | NAN;
  haMd.dur = a["media_duration"] | NAN;
  haMd.posAt = plParseIsoUtc(a["media_position_updated_at"].as<const char*>());

  haMd.sourceCount = 0;
  for (JsonVariant v : a["source_list"].as<JsonArray>()) {
    if (haMd.sourceCount >= HA_SRC_MAX) break;
    const char* name = v.as<const char*>();
    if (name && *name) haMd.sources[haMd.sourceCount++] = name;
  }
  haMd.known = true;
}

static void haPollItem(HaItem& it, unsigned long intervalMs) {
  JsonDocument doc;
  int code = haFetchState(it.id, doc);
  unsigned long now = millis();
  if (code == 200) {
    haApplyItem(it, doc);
    it.nextMs = now + intervalMs;
  } else if (code == 404) {
    if (it.state != "not found") haDataChanged = true;
    it.state = "not found";
    it.known = true;
    it.nextMs = now + 30000;
  } else {
    haSetError(code);
    it.nextMs = now + 5000;
    haNextPollMs = now + 3000;
  }
}

static void haPollMedia() {
  JsonDocument doc;
  int code = haFetchState(haMd.id, doc);
  unsigned long now = millis();
  if (code == 200) {
    haApplyMedia(doc);
    haMd.nextMs = now + (haMd.state == "playing" ? 3000 : 5000);
  } else {
    haSetError(code);
    haMd.nextMs = now + 5000;
    haNextPollMs = now + 3000;
  }
}

// album cover (JPEG streamed through the ROM decoder)
static const int COVER_PX = 80;
static uint16_t coverBuf[COVER_PX * COVER_PX];
static uint8_t coverPool[4096];
static String coverFor = "";        // key of the cover currently in coverBuf
static String coverFailedFor = "";  // key that could not be decoded
static String coverDrawnFor = "";   // what is on screen ("-" = placeholder)

struct CoverCtx {
  WiFiClient* s;
  long remaining;
  int offX;
  int offY;
};

// The proxy URL contains a rotating access token; ignore it when comparing covers.
static String plCoverKey(const String& pic) {
  int t = pic.indexOf("token=");
  if (t < 0) return pic;
  int e = pic.indexOf('&', t);
  return pic.substring(0, t) + (e >= 0 ? pic.substring(e + 1) : String(""));
}

static UINT coverIn(JDEC* jd, BYTE* buf, UINT n) {
  CoverCtx* c = (CoverCtx*)jd->device;
  if (c->remaining >= 0 && (long)n > c->remaining) n = (UINT)c->remaining;
  UINT got = 0;
  uint8_t tmp[64];
  unsigned long last = millis();
  while (got < n) {
    if (millis() - last > 4000) break;
    int avail = c->s->available();
    if (avail <= 0) {
      if (!c->s->connected()) break;
      delay(1);
      continue;
    }
    int want = (int)min((UINT)avail, n - got);
    int r;
    if (buf) {
      r = c->s->read(buf + got, want);
    } else {
      if (want > (int)sizeof(tmp)) want = sizeof(tmp);
      r = c->s->read(tmp, want);
    }
    if (r <= 0) continue;
    got += r;
    if (c->remaining >= 0) c->remaining -= r;
    last = millis();
  }
  return got;
}

static UINT coverOut(JDEC* jd, void* bitmap, JRECT* r) {
  CoverCtx* c = (CoverCtx*)jd->device;
  BYTE* p = (BYTE*)bitmap;
  for (int y = r->top; y <= r->bottom; y++) {
    for (int x = r->left; x <= r->right; x++) {
      uint8_t R = p[0], G = p[1], B = p[2];
      p += 3;
      int dx = x - c->offX;
      int dy = y - c->offY;
      if (dx >= 0 && dx < COVER_PX && dy >= 0 && dy < COVER_PX) {
        coverBuf[dy * COVER_PX + dx] = ((R & 0xF8) << 8) | ((G & 0xFC) << 3) | (B >> 3);
      }
    }
  }
  return 1;
}

static bool haFetchCover(const String& pic) {
  bool sameHost = pic.startsWith("/");
  String url = sameHost ? haUrl + pic : pic;
  if (!url.startsWith("http")) return false;
  if (!sameHost) haDropConnection();  // never send the HA token to another host

  int code = haOpen("GET", url, "", sameHost);
  if (code != 200) {
    if (code > 0) haDropConnection();
    return false;
  }
  long len = haHttp.getSize();
  if (len <= 0 || len > 800000) {
    haDropConnection();
    return false;
  }

  CoverCtx ctx{haHttp.getStreamPtr(), len, 0, 0};
  JDEC jd;
  bool ok = false;
  JRESULT rc = jd_prepare(&jd, coverIn, coverPool, sizeof(coverPool), &ctx);
  if (rc == JDR_OK) {
    uint8_t scale = 0;
    while (scale < 3 && (int)(jd.width >> scale) > COVER_PX) scale++;
    ctx.offX = ((int)(jd.width >> scale) - COVER_PX) / 2;
    ctx.offY = ((int)(jd.height >> scale) - COVER_PX) / 2;
    for (int i = 0; i < COVER_PX * COVER_PX; i++) coverBuf[i] = COL_PANEL_ALT;
    rc = jd_decomp(&jd, coverOut, scale);
    ok = (rc == JDR_OK);
  }

  // read the rest of the body so the keep-alive connection stays usable
  WiFiClient* s = ctx.s;
  uint8_t tmp[128];
  unsigned long last = millis();
  while (ctx.remaining > 0 && millis() - last < 3000) {
    int a = s->available();
    if (a <= 0) {
      if (!s->connected()) break;
      delay(1);
      continue;
    }
    long want = min((long)sizeof(tmp), min((long)a, ctx.remaining));
    int r = s->read(tmp, (size_t)want);
    if (r > 0) {
      ctx.remaining -= r;
      last = millis();
    }
  }

  if (ctx.remaining != 0 || !sameHost) haDropConnection();
  else haHttp.end();
  return ok;
}

// calendar
static time_t plParseCalTime(JsonVariantConst v, bool& allDay) {
  const char* dt = v["dateTime"].as<const char*>();
  if (dt) {
    allDay = false;
    return plParseIsoUtc(dt);
  }
  const char* d = v["date"].as<const char*>();
  int Y, M, D;
  if (d && sscanf(d, "%d-%d-%d", &Y, &M, &D) == 3) {
    struct tm t = {};
    t.tm_year = Y - 1900;
    t.tm_mon = M - 1;
    t.tm_mday = D;
    t.tm_isdst = -1;
    allDay = true;
    return mktime(&t);
  }
  return 0;
}

static void calFetch() {
  time_t now = time(nullptr);
  if (now < 1700000000) {
    calNextMs = millis() + 10000;
    return;
  }

  CalEvent tmp[CAL_MAX];
  int n = 0;
  bool anyOk = false;
  int lastErr = 0;
  String range = "?start=" + plUtcStamp(now) + "&end=" + plUtcStamp(now + 7L * 86400L);

  JsonDocument filter;
  filter[0]["summary"] = true;
  filter[0]["start"] = true;
  filter[0]["end"] = true;

  for (int c = 0; c < HA_CAL_COUNT; c++) {
    if (haCal[c].length() == 0) continue;
    JsonDocument doc;
    int code = haGetJson("/api/calendars/" + haCal[c] + range, filter, doc);
    if (code != 200) {
      lastErr = code;
      continue;
    }
    anyOk = true;

    for (JsonVariantConst e : doc.as<JsonArrayConst>()) {
      CalEvent ev;
      bool endAllDay = false;
      ev.start = plParseCalTime(e["start"], ev.allDay);
      ev.end = plParseCalTime(e["end"], endAllDay);
      if (!ev.start) continue;
      if (ev.end && ev.end <= now) continue;
      ev.title = plAscii(e["summary"] | "");
      if (ev.title.length() == 0) ev.title = "(no title)";

      int pos = n;
      while (pos > 0 && tmp[pos - 1].start > ev.start) pos--;
      if (pos >= CAL_MAX) continue;
      int last = (n < CAL_MAX) ? n : CAL_MAX - 1;
      for (int k = last; k > pos; k--) tmp[k] = tmp[k - 1];
      tmp[pos] = ev;
      if (n < CAL_MAX) n++;
    }
  }

  if (anyOk) {
    for (int i = 0; i < n; i++) calEvents[i] = tmp[i];
    calCount = n;
    calKnown = true;
    calError = "";
    calNextMs = millis() + 5UL * 60UL * 1000UL;
  } else {
    calError = lastErr == 404 ? "Calendar not found" : (lastErr == 401 ? "Token invalid" : "Calendar unavailable");
    calKnown = true;
    calNextMs = millis() + 60000UL;
    haSetError(lastErr);
  }
  haDataChanged = true;
}

static const char* const PL_WD[7] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};

static String calDayLabel(time_t t, bool shortForm) {
  time_t now = time(nullptr);
  int d = ymdFromLocal(t);
  if (d == ymdFromLocal(now)) return "Today";
  if (d == ymdFromLocal(now + 86400)) return shortForm ? "Tmrw" : "Tomorrow";
  struct tm lt;
  localtime_r(&t, &lt);
  if (shortForm) return String(PL_WD[lt.tm_wday]);
  char b[20];
  if (useUsRegionFormat()) snprintf(b, sizeof(b), "%s %d/%d", PL_WD[lt.tm_wday], lt.tm_mon + 1, lt.tm_mday);
  else snprintf(b, sizeof(b), "%s %d.%d.", PL_WD[lt.tm_wday], lt.tm_mday, lt.tm_mon + 1);
  return String(b);
}

static String calTimeLabel(const CalEvent& e) {
  if (e.allDay) return "All day";
  time_t now = time(nullptr);
  if (e.start <= now && e.end > now) return "Now";
  struct tm lt;
  localtime_r(&e.start, &lt);
  return formatMinuteOfDay(lt.tm_hour * 60 + lt.tm_min);
}

// settings
static String plPref(const String& key) {
  return prefs.isKey(key.c_str()) ? prefs.getString(key.c_str(), "") : String("");
}

static String plCleanEntity(String s) {
  s.trim();
  s.toLowerCase();
  String out;
  for (size_t i = 0; i < s.length(); i++) {
    char c = s[i];
    if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '.') out += c;
  }
  return out.indexOf('.') > 0 ? out : String("");
}

static String plCleanUrl(String s) {
  s.trim();
  while (s.endsWith("/")) s.remove(s.length() - 1);
  if (!s.startsWith("http://") && !s.startsWith("https://")) return "";
  return s;
}

void pluginsLoadSettings() {
  haUrl = plCleanUrl(plPref("haUrl"));
  haToken = plPref("haToken");

  for (int i = 0; i < HA_SW_COUNT; i++) {
    haSw[i] = HaItem();
    haSw[i].id = plPref(String("haSw") + i);
    haSw[i].label = plPref(String("haSwL") + i);
  }
  for (int i = 0; i < HA_SN_COUNT; i++) {
    haSn[i] = HaItem();
    haSn[i].id = plPref(String("haSn") + i);
    haSn[i].label = plPref(String("haSnL") + i);
  }
  for (int i = 0; i < HA_CAL_COUNT; i++) haCal[i] = plPref(String("haCal") + i);

  haMd = HaMedia();
  haMd.id = plPref("haMedia");
  coverFor = "";
  coverFailedFor = "";
  coverDrawnFor = "";

  calCount = 0;
  calKnown = false;
  calError = "";
  calNextMs = 0;

  haTls.stop();
  haPlain.stop();
  haTls.setInsecure();
  haTls.setHandshakeTimeout(8);
  haNextPollMs = 0;
  haLastError = "";
  haErrorUntil = 0;
  haDataChanged = true;
}

// text for tiles
static String haItemTitle(const HaItem& it) {
  if (it.label.length()) return it.label;
  if (it.name.length()) return it.name;
  int dot = it.id.indexOf('.');
  return plCap(dot > 0 ? it.id.substring(dot + 1) : it.id);
}

static String haNumberText(const String& s) {
  char* end = nullptr;
  float f = strtof(s.c_str(), &end);
  if (s.length() == 0 || !end || *end != 0) return plCap(s);
  int dot = s.indexOf('.');
  if (dot >= 0 && (int)s.length() - dot - 1 > 1) return String(f, fabsf(f) >= 100 ? 0 : 1);
  return s;
}

static String haSensorValue(const HaItem& it) {
  if (!it.known) return "...";
  if (it.state == "unavailable" || it.state == "unknown") return "n/a";
  if (it.state == "not found") return "?";
  return haNumberText(it.state);
}

static String haJoinValueUnit(const String& v, const String& u) {
  if (u.length() == 0) return v;
  if (u == "%" || u == "C" || u == "F") return v + u;
  return v + " " + u;
}

String haSensorTileLabel(int k, int maxW) {
  if (k < 0 || k >= HA_SN_COUNT) return "HA sensor";
  if (haSn[k].id.length() == 0) return String("HA sensor ") + String(k + 1);
  return plFit(haItemTitle(haSn[k]), 2, maxW);
}

String haSensorBigValue(int k, int maxW) {
  if (k < 0 || k >= HA_SN_COUNT || haSn[k].id.length() == 0) return "--";
  String v = haSensorValue(haSn[k]);
  String joined = haJoinValueUnit(v, haSn[k].unit);
  if (tft.textWidth(joined, 4) <= maxW) return joined;
  return plFit(v, 4, maxW);
}

String haSensorSmallValue(int k, int maxW) {
  if (k < 0 || k >= HA_SN_COUNT || haSn[k].id.length() == 0) return haConfigured() ? "Not set" : "Setup: /smart";
  String v = haSensorValue(haSn[k]);
  String joined = haJoinValueUnit(v, haSn[k].unit);
  if (tft.textWidth(joined, 4) <= maxW) return "";
  return plFit(haSn[k].unit, 1, maxW);
}

static bool haItemActive(const HaItem& it) {
  const String& s = it.state;
  return s == "on" || s == "open" || s == "opening" || s == "playing" || s == "unlocked";
}

static String haSwitchText(const HaItem& it, String& small) {
  small = "";
  if (!it.known) return "...";
  if (it.state == "unavailable" || it.state == "unknown") return "n/a";
  if (it.state == "not found") { small = "check entity"; return "?"; }

  String d = plDomain(it.id);
  if (d == "scene" || d == "button" || d == "input_button") { small = "tap to run"; return "Run"; }
  if (d == "script") { small = "tap to run"; return it.state == "on" ? "Running" : "Run"; }
  if (d == "light" && it.state == "on" && it.bri >= 0) small = String((it.bri * 100 + 127) / 255) + "% brightness";
  if (it.state == "on") return "On";
  if (it.state == "off") return "Off";
  return plCap(it.state);
}

// color helpers
static uint16_t plHsv565(float h, float s, float v) {  // h 0..360, s/v 0..1
  h = fmodf(h, 360.0f);
  if (h < 0) h += 360.0f;
  float c = v * s, hp = h / 60.0f, x = c * (1 - fabsf(fmodf(hp, 2.0f) - 1)), r = 0, g = 0, b = 0;
  if (hp < 1) { r = c; g = x; }
  else if (hp < 2) { r = x; g = c; }
  else if (hp < 3) { g = c; b = x; }
  else if (hp < 4) { g = x; b = c; }
  else if (hp < 5) { r = x; b = c; }
  else { r = c; b = x; }
  float m = v - c;
  return tft.color565((uint8_t)((r + m) * 255), (uint8_t)((g + m) * 255), (uint8_t)((b + m) * 255));
}

static uint16_t plKelvin565(int k) {  // Tanner Helland approximation
  float t = k / 100.0f, r, g, b;
  if (t <= 66) {
    r = 255;
    g = 99.4708f * logf(t) - 161.1196f;
    b = t <= 19 ? 0 : 138.5177f * logf(t - 10) - 305.0448f;
  } else {
    r = 329.6987f * powf(t - 60, -0.1332f);
    g = 288.1222f * powf(t - 60, -0.0755f);
    b = 255;
  }
  return tft.color565((uint8_t)constrain(r, 0.0f, 255.0f), (uint8_t)constrain(g, 0.0f, 255.0f), (uint8_t)constrain(b, 0.0f, 255.0f));
}

// current light color for the tile dot / preview, -1 if none
static int32_t haLightColor(const HaItem& it) {
  if (it.state != "on") return -1;
  if (it.colorMode == "color_temp" && it.kelvin > 0) return plKelvin565(it.kelvin);
  if (it.canColor && !isnan(it.hue) && !isnan(it.sat)) return plHsv565(it.hue, it.sat / 100.0f, 1.0f);
  if (it.canTemp && it.kelvin > 0) return plKelvin565(it.kelvin);
  return -1;
}

// drawing
static void plDrawTile(int x, int y, int w, int h, const String& label, const String& big, const String& small,
                       bool active, bool empty, String& cache, bool force, int32_t dot = -1) {
  String sig = label + "|" + big + "|" + small + "|" + String(active) + String(empty) + "|" + String(dot) + "|" +
               String(COL_ACCENT) + "|" + String(COL_PANEL) + "|" + String(COL_TEXT);
  if (!force && sig == cache) return;
  cache = sig;

  uint16_t bg = active ? COL_ACCENT : COL_PANEL;
  uint16_t fg = active ? TFT_BLACK : COL_TEXT;
  uint16_t dim = active ? TFT_BLACK : COL_DIM;
  uint16_t acc = active ? TFT_BLACK : COL_ACCENT;

  sprPlug.setColorDepth(16);
  sprPlug.createSprite(w, h);
  sprPlug.fillSprite(COL_BG);
  sprPlug.fillRoundRect(0, 0, w, h, 10, bg);
  sprPlug.drawRoundRect(0, 0, w, h, 10, empty ? COL_STROKE : COL_ACCENT);
  sprPlug.setTextDatum(TL_DATUM);

  sprPlug.setTextColor(empty ? COL_STROKE : dim, bg);
  sprPlug.drawString(plFit(label, 2, w - (dot >= 0 ? 34 : 20)), 10, 7, 2);
  if (dot >= 0) {
    sprPlug.fillCircle(w - 14, 14, 6, (uint16_t)dot);
    sprPlug.drawCircle(w - 14, 14, 7, active ? TFT_BLACK : COL_STROKE);
  }

  if (empty) {
    sprPlug.setTextColor(COL_STROKE, bg);
    sprPlug.drawString("Empty", 10, 30, 2);
  } else {
    sprPlug.setTextColor(fg, bg);
    if (tft.textWidth(big, 4) <= w - 20) sprPlug.drawString(big, 10, 25, 4);
    else sprPlug.drawString(plFit(big, 2, w - 20), 10, 30, 2);

    if (small.length()) {
      sprPlug.setTextColor(acc, bg);
      sprPlug.drawString(plFit(small, 1, w - 20), 10, h - 13, 1);
    }
  }

  sprPlug.pushSprite(x, y, COL_BG);
  sprPlug.deleteSprite();
}

static void plDrawSetupHint(int x, int y, int w, int h, const char* what) {
  drawCard(x, y, w, h, true);
  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(COL_ACCENT, COL_PANEL);
  tft.drawString("Not set up yet", x + 12, y + 12, 2);
  String msg = String("Open http://") + WiFi.localIP().toString() + "/smart in your browser and add " + what + ".";
  drawWrappedTextLimited(x + 12, y + 38, w - 24, msg, 2, COL_TEXT, COL_PANEL, 6);
}

// Small status text in the top bar (left of the sleep button)
static String plTopStatusCache = "";
static void plDrawTopStatus(bool force) {
  String txt = "";
  uint16_t col = COL_DIM;
  if (haConfigured()) {
    if (!plTimeReached(haErrorUntil) && haLastError.length()) {
      txt = haLastError;
      col = COL_RED;
    } else {
      txt = "HA";
      col = COL_GREEN;
    }
  }
  String sig = txt + "|" + String(col);
  if (!force && sig == plTopStatusCache) return;
  plTopStatusCache = sig;

  tft.fillRect(SCREEN_W - 128, 6, 88, 22, COL_PANEL_ALT);
  if (txt.length()) {
    tft.setTextDatum(MR_DATUM);
    tft.setTextColor(col, COL_PANEL_ALT);
    tft.drawString(txt, SCREEN_W - 42, 17, 1);
    tft.setTextDatum(TL_DATUM);
  }
}

// =========================================================
// Overlays: light dimmer (+ color) and display brightness. Sliders can be dragged.
// =========================================================
enum PlOverlay { OV_NONE = 0, OV_DIMMER, OV_DISPLAY };
enum OvView { OVV_DIM = 0, OVV_COLOR };
enum OvDrag { DRG_NONE = 0, DRG_BRI, DRG_HUE, DRG_SAT, DRG_TEMP };

static PlOverlay plOv = OV_NONE;
static OvView ovView = OVV_DIM;
static OvDrag ovDrag = DRG_NONE;
static int ovLight = -1;          // index into haSw for the dimmer
static int ovValue = 0;           // brightness 0..100
static float ovHue = 30;          // 0..360
static float ovSat = 80;          // 0..100
static int ovKelvin = 3000;
static bool ovUseTemp = false;    // preview shows white temperature instead of hue
static bool ovWaitRelease = false;
static String ovValueCache = "";
static String ovBtnCache = "";
static bool plCalPending = false;

// geometry below is set in pluginsApplyLayout()
static const int OV_SL_X = 24, OV_PRE_GAP = 4;
static int OV_SL_W = 192, OV_SL_Y = 112, OV_SL_H = 30, OV_HIT_PAD = 14;
static int OV_TITLE_Y = 48, OV_VAL_Y = 86;
static int OV_PRE_Y = 166, OV_PRE_H = 32, OV_PRE_W = 45;
static int OV_BOT_Y = 214, OV_BOT_H = 34;
static const int OV_PRESETS_LIGHT[4] = {10, 30, 60, 100};
static const int OV_PRESETS_DISP[4] = {25, 50, 75, 100};

// color view geometry
static int CV_HUE_Y = 76, CV_SAT_Y = 114, CV_TMP_Y = 152, CV_BAR_H = 26, CV_PREV_Y = 56;
static int CV_SW_Y = 186, CV_SW_H = 20, CV_SW_W = 24;
static const int CV_SW_GAP = 4;
static const float CV_SW_HUE[7] = {0, 30, 55, 120, 190, 240, 290};
static const int CV_SW_KELVIN[7] = {2200, 2700, 3000, 3500, 4000, 5000, 6500};

bool pluginOverlayActive() {
  return plOv != OV_NONE;
}

static int ovMin() {
  return plOv == OV_DISPLAY ? 5 : 1;
}

static bool ovLightOn() {
  return ovLight >= 0 && haSw[ovLight].state == "on";
}

static bool ovHasColorView() {
  return plOv == OV_DIMMER && ovLight >= 0 && (haSw[ovLight].canColor || haSw[ovLight].canTemp);
}

static void ovDrawButton(int x, int y, int w, int h, const String& label, bool primary) {
  uint16_t bg = primary ? COL_ACCENT : COL_PANEL_ALT;
  tft.fillRoundRect(x, y, w, h, 9, bg);
  tft.drawRoundRect(x, y, w, h, 9, primary ? COL_ACCENT : COL_STROKE);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(primary ? TFT_BLACK : COL_TEXT, bg);
  tft.drawString(label, x + w / 2, y + h / 2, 2);
  tft.setTextDatum(TL_DATUM);
}

// brightness view
static void ovDrawValueAndSlider(bool force) {
  bool showOff = plOv == OV_DIMMER && !ovLightOn() && ovDrag != DRG_BRI;
  String txt = showOff ? String("Off") : String(ovValue) + "%";
  String sig = txt + "|" + String(ovValue) + "|" + String(showOff) + "|" + String(COL_ACCENT);
  if (!force && sig == ovValueCache) return;
  ovValueCache = sig;

  tft.fillRect(SCREEN_W / 2 - 80, OV_VAL_Y - 16, 160, 32, COL_PANEL);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(showOff ? COL_DIM : COL_TEXT, COL_PANEL);
  tft.drawString(txt, SCREEN_W / 2, OV_VAL_Y, 4);
  tft.setTextDatum(TL_DATUM);

  int v = showOff ? 0 : ovValue;
  tft.fillRect(OV_SL_X - 6, OV_SL_Y - 5, OV_SL_W + 12, OV_SL_H + 10, COL_PANEL);
  tft.fillRoundRect(OV_SL_X, OV_SL_Y, OV_SL_W, OV_SL_H, 10, COL_PANEL_ALT);
  int fw = OV_SL_W * v / 100;
  if (fw > 0) tft.fillRoundRect(OV_SL_X, OV_SL_Y, max(fw, 20), OV_SL_H, 10, COL_ACCENT);
  int hx = constrain(OV_SL_X + fw, OV_SL_X + 3, OV_SL_X + OV_SL_W - 3);
  tft.fillRoundRect(hx - 3, OV_SL_Y - 4, 7, OV_SL_H + 8, 3, COL_TEXT);
}

// bottom row: two or three buttons of equal width
static int ovBotW(int count) {
  return (OV_SL_W - 8) / count;
}

static int ovBotX(int i, int count) {
  return OV_SL_X + i * (ovBotW(count) + (count == 2 ? 8 : 4));
}

// index of the bottom button at x
static int ovBotHit(int x, int count) {
  for (int i = count - 1; i > 0; i--) {
    if (x >= ovBotX(i, count) - 2) return i;
  }
  return 0;
}

static int ovBotCount() {
  return (plOv == OV_DISPLAY || ovHasColorView()) ? 3 : 2;
}

static void ovDrawButtons(bool force) {
  int n = ovBotCount();
  String left = plOv == OV_DISPLAY ? String("Touch") : String(ovLightOn() ? "Turn off" : "Turn on");
  String sig = left + "|" + String(n) + "|" + String(COL_ACCENT);
  if (!force && sig == ovBtnCache) return;
  ovBtnCache = sig;

  const int* pre = plOv == OV_DISPLAY ? OV_PRESETS_DISP : OV_PRESETS_LIGHT;
  for (int i = 0; i < 4; i++) {
    ovDrawButton(OV_SL_X + i * (OV_PRE_W + OV_PRE_GAP), OV_PRE_Y, OV_PRE_W, OV_PRE_H, String(pre[i]) + "%", false);
  }
  tft.fillRect(20, OV_BOT_Y, SCREEN_W - 40, OV_BOT_H, COL_PANEL);
  ovDrawButton(ovBotX(0, n), OV_BOT_Y, ovBotW(n), OV_BOT_H, left, false);
  if (n == 3) ovDrawButton(ovBotX(1, n), OV_BOT_Y, ovBotW(n), OV_BOT_H, plOv == OV_DISPLAY ? "Rotate" : "Color", false);
  ovDrawButton(ovBotX(n - 1, n), OV_BOT_Y, ovBotW(n), OV_BOT_H, "Close", true);
}

// color view
static uint16_t ovPreviewColor() {
  return ovUseTemp ? plKelvin565(ovKelvin) : plHsv565(ovHue, ovSat / 100.0f, 1.0f);
}

static void ovDrawPreview() {
  tft.fillCircle(SCREEN_W - 28, CV_PREV_Y, 8, ovPreviewColor());
  tft.drawCircle(SCREEN_W - 28, CV_PREV_Y, 9, COL_STROKE);
}

static void ovMarker(int x, int y) {
  tft.fillRect(x - 2, y - 4, 5, CV_BAR_H + 8, COL_TEXT);
  tft.drawRect(x - 3, y - 5, 7, CV_BAR_H + 10, TFT_BLACK);
}

static void ovDrawHueBar() {
  tft.fillRect(OV_SL_X - 6, CV_HUE_Y - 6, OV_SL_W + 12, CV_BAR_H + 12, COL_PANEL);
  for (int i = 0; i < OV_SL_W; i++) tft.drawFastVLine(OV_SL_X + i, CV_HUE_Y, CV_BAR_H, plHsv565(i * 360.0f / OV_SL_W, 1.0f, 1.0f));
  if (!ovUseTemp) ovMarker(OV_SL_X + (int)(ovHue * (OV_SL_W - 1) / 360.0f), CV_HUE_Y);
}

static void ovDrawSatBar() {
  tft.fillRect(OV_SL_X - 6, CV_SAT_Y - 6, OV_SL_W + 12, CV_BAR_H + 12, COL_PANEL);
  for (int i = 0; i < OV_SL_W; i++) tft.drawFastVLine(OV_SL_X + i, CV_SAT_Y, CV_BAR_H, plHsv565(ovHue, (float)i / (OV_SL_W - 1), 1.0f));
  if (!ovUseTemp) ovMarker(OV_SL_X + (int)(ovSat * (OV_SL_W - 1) / 100.0f), CV_SAT_Y);
}

static void ovDrawTempBar() {
  const HaItem& it = haSw[ovLight];
  tft.fillRect(OV_SL_X - 6, CV_TMP_Y - 6, OV_SL_W + 12, CV_BAR_H + 12, COL_PANEL);
  for (int i = 0; i < OV_SL_W; i++) {
    int k = it.kMin + (it.kMax - it.kMin) * i / (OV_SL_W - 1);
    tft.drawFastVLine(OV_SL_X + i, CV_TMP_Y, CV_BAR_H, plKelvin565(k));
  }
  if (ovUseTemp) ovMarker(OV_SL_X + (ovKelvin - it.kMin) * (OV_SL_W - 1) / max(1, it.kMax - it.kMin), CV_TMP_Y);
}

static void ovDrawSwatches() {
  const HaItem& it = haSw[ovLight];
  for (int i = 0; i < 7; i++) {
    int x = OV_SL_X + i * (CV_SW_W + CV_SW_GAP);
    uint16_t c = it.canColor ? plHsv565(CV_SW_HUE[i], 1.0f, 1.0f) : plKelvin565(constrain(CV_SW_KELVIN[i], it.kMin, it.kMax));
    tft.fillRoundRect(x, CV_SW_Y, CV_SW_W, CV_SW_H, 6, c);
    tft.drawRoundRect(x, CV_SW_Y, CV_SW_W, CV_SW_H, 6, COL_STROKE);
  }
}

static void ovDrawColorView() {
  const HaItem& it = haSw[ovLight];
  if (it.canColor) {
    ovDrawHueBar();
    ovDrawSatBar();
  } else {
    tft.setTextColor(COL_DIM, COL_PANEL);
    tft.drawString("White tone", OV_SL_X, CV_SAT_Y + 4, 2);
  }
  if (it.canTemp) ovDrawTempBar();
  ovDrawSwatches();
  ovDrawPreview();
  ovDrawButton(ovBotX(0, 2), OV_BOT_Y, ovBotW(2), OV_BOT_H, "Brightness", false);
  ovDrawButton(ovBotX(1, 2), OV_BOT_Y, ovBotW(2), OV_BOT_H, "Close", true);
}

static void ovLoadColorFromLight() {
  const HaItem& it = haSw[ovLight];
  if (!isnan(it.hue)) ovHue = it.hue;
  if (!isnan(it.sat)) ovSat = it.sat;
  if (it.kelvin > 0) ovKelvin = it.kelvin;
  ovKelvin = constrain(ovKelvin, it.kMin, it.kMax);
  ovUseTemp = it.canTemp && (!it.canColor || it.colorMode == "color_temp");
}

// common
void drawPluginOverlay() {
  drawCard(8, CARD_Y, CARD_W, CARD_H, true);
  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(COL_ACCENT, COL_PANEL);
  String title = plOv == OV_DISPLAY ? String("Display") : (ovLight >= 0 ? haItemTitle(haSw[ovLight]) : String("Light"));
  tft.drawString(plFit(title, 2, ovView == OVV_COLOR ? SCREEN_W - 70 : SCREEN_W - 40), 18, OV_TITLE_Y, 2);
  ovValueCache = "";
  ovBtnCache = "";
  if (ovView == OVV_COLOR && ovLight >= 0) {
    ovDrawColorView();
  } else {
    ovDrawValueAndSlider(true);
    ovDrawButtons(true);
  }
}

void updatePluginOverlay() {
  if (plOv == OV_NONE || ovView == OVV_COLOR) return;
  if (plOv == OV_DIMMER && ovDrag != DRG_BRI && ovLight >= 0 && haSw[ovLight].bri >= 0) {
    ovValue = max(1, (haSw[ovLight].bri * 100 + 127) / 255);
  }
  ovDrawValueAndSlider(false);
  ovDrawButtons(false);
}

static void plCloseOverlay() {
  plOv = OV_NONE;
  ovView = OVV_DIM;
  ovLight = -1;
  ovDrag = DRG_NONE;
  pageDirty = true;
}

static void plOpenDimmer(int i) {
  plOv = OV_DIMMER;
  ovView = OVV_DIM;
  ovLight = i;
  ovValue = haSw[i].bri >= 0 ? max(1, (haSw[i].bri * 100 + 127) / 255) : 100;
  ovDrag = DRG_NONE;
  ovWaitRelease = true;
  pageDirty = true;
}

void openDisplayOverlay() {
  plOv = OV_DISPLAY;
  ovView = OVV_DIM;
  ovValue = max(5, (displayBrightness * 100 + 127) / 255);
  ovDrag = DRG_NONE;
  ovWaitRelease = true;
  pageDirty = true;
}

static void ovApplyLive() {
  if (plOv == OV_DISPLAY) {
    displayBrightness = constrain(ovValue * 255 / 100, 8, 255);
    if (!sleepDimmed && !sleepOff) setBacklight(BL_FULL);
  }
}

static void ovCommitBrightness() {
  if (plOv == OV_DISPLAY) {
    ovApplyLive();
    prefs.putInt("dispBri", displayBrightness);
    clearHomeSlotCaches();
    return;
  }
  if (plOv == OV_DIMMER && ovLight >= 0) {
    HaItem& it = haSw[ovLight];
    int code = haCallService("light", "turn_on", String("{\"entity_id\":\"") + it.id + "\",\"brightness_pct\":" + String(ovValue) + "}");
    if (code == 200) {
      it.state = "on";
      it.bri = ovValue * 255 / 100;
    }
    it.nextMs = millis() + 900;
    haDataChanged = true;
  }
}

static void ovCommitColor() {
  if (ovLight < 0) return;
  HaItem& it = haSw[ovLight];
  String body = String("{\"entity_id\":\"") + it.id + "\",";
  if (ovUseTemp) {
    body += "\"color_temp_kelvin\":" + String(ovKelvin) + "}";
  } else {
    body += "\"hs_color\":[" + String(ovHue, 1) + "," + String(ovSat, 1) + "]}";
  }
  int code = haCallService("light", "turn_on", body);
  if (code == 200) {
    it.state = "on";
    if (ovUseTemp) {
      it.colorMode = "color_temp";
      it.kelvin = ovKelvin;
    } else {
      it.colorMode = "hs";
      it.hue = ovHue;
      it.sat = ovSat;
    }
  }
  it.nextMs = millis() + 900;
  haDataChanged = true;
}

// which slider is under (x, y)?
static OvDrag ovHitSlider(int x, int y) {
  if (x < OV_SL_X - 12 || x > OV_SL_X + OV_SL_W + 12) return DRG_NONE;
  if (ovView == OVV_DIM) return (y >= OV_SL_Y - OV_HIT_PAD && y < OV_SL_Y + OV_SL_H + OV_HIT_PAD) ? DRG_BRI : DRG_NONE;
  if (ovLight < 0) return DRG_NONE;
  const HaItem& it = haSw[ovLight];
  if (it.canColor && y >= CV_HUE_Y - 6 && y < CV_HUE_Y + CV_BAR_H + 6) return DRG_HUE;
  if (it.canColor && y >= CV_SAT_Y - 6 && y < CV_SAT_Y + CV_BAR_H + 6) return DRG_SAT;
  if (it.canTemp && y >= CV_TMP_Y - 6 && y < CV_TMP_Y + CV_BAR_H + 6) return DRG_TEMP;
  return DRG_NONE;
}

// drag on sliders is tracked continuously from pluginsTick
static void ovTrackDrag() {
  int x, y;
  bool down = readTouchXY(x, y);
  if (ovWaitRelease) {
    if (!down) ovWaitRelease = false;
    return;
  }

  if (down) {
    OvDrag target = ovDrag != DRG_NONE ? ovDrag : ovHitSlider(x, y);
    if (target == DRG_NONE) return;
    ovDrag = target;
    lastInteractionMs = millis();
    float f = constrain((float)(x - OV_SL_X) / (OV_SL_W - 1), 0.0f, 1.0f);

    if (target == DRG_BRI) {
      int v = constrain((int)(f * 100), ovMin(), 100);
      if (v != ovValue) {
        ovValue = v;
        ovApplyLive();
      }
      ovDrawValueAndSlider(false);
    } else if (target == DRG_HUE) {
      float h = f * 360.0f;
      if (fabsf(h - ovHue) >= 1 || ovUseTemp) {
        ovHue = h;
        ovUseTemp = false;
        ovDrawHueBar();
        ovDrawSatBar();
        if (haSw[ovLight].canTemp) ovDrawTempBar();
        ovDrawPreview();
      }
    } else if (target == DRG_SAT) {
      float sv = f * 100.0f;
      if (fabsf(sv - ovSat) >= 1 || ovUseTemp) {
        ovSat = sv;
        bool wasTemp = ovUseTemp;
        ovUseTemp = false;
        ovDrawSatBar();
        if (wasTemp) {
          ovDrawHueBar();
          if (haSw[ovLight].canTemp) ovDrawTempBar();
        }
        ovDrawPreview();
      }
    } else if (target == DRG_TEMP) {
      const HaItem& it = haSw[ovLight];
      int k = it.kMin + (int)(f * (it.kMax - it.kMin));
      if (abs(k - ovKelvin) >= 20 || !ovUseTemp) {
        bool wasColor = !ovUseTemp;
        ovKelvin = k;
        ovUseTemp = true;
        ovDrawTempBar();
        if (wasColor && it.canColor) {
          ovDrawHueBar();
          ovDrawSatBar();
        }
        ovDrawPreview();
      }
    }
  } else if (ovDrag != DRG_NONE) {
    OvDrag done = ovDrag;
    ovDrag = DRG_NONE;
    if (done == DRG_BRI) {
      ovCommitBrightness();
      ovDrawValueAndSlider(false);
      ovDrawButtons(false);
    } else {
      ovCommitColor();
    }
  }
}

static bool handleOverlayTouch(int x, int y) {
  if (y >= SCREEN_H - NAV_H) {  // nav bar: close overlay and let the nav switch pages
    plCloseOverlay();
    return false;
  }
  if (ovHitSlider(x, y) != DRG_NONE) return true;  // handled by ovTrackDrag

  // color view
  if (ovView == OVV_COLOR) {
    if (y >= CV_SW_Y && y < CV_SW_Y + CV_SW_H + 4) {
      int idx = (x - OV_SL_X) / (CV_SW_W + CV_SW_GAP);
      if (idx >= 0 && idx < 7) {
        const HaItem& it = haSw[ovLight];
        if (it.canColor) {
          ovHue = CV_SW_HUE[idx];
          ovSat = 100;
          ovUseTemp = false;
        } else {
          ovKelvin = constrain(CV_SW_KELVIN[idx], it.kMin, it.kMax);
          ovUseTemp = true;
        }
        ovCommitColor();
        if (it.canColor) {
          ovDrawHueBar();
          ovDrawSatBar();
        }
        if (it.canTemp) ovDrawTempBar();
        ovDrawPreview();
      }
      return true;
    }
    if (y >= OV_BOT_Y && y < OV_BOT_Y + OV_BOT_H) {
      if (ovBotHit(x, 2) == 1) {
        plCloseOverlay();
      } else {
        ovView = OVV_DIM;
        pageDirty = true;
      }
    }
    return true;
  }

  // brightness view
  if (y >= OV_PRE_Y && y < OV_PRE_Y + OV_PRE_H) {
    int idx = (x - OV_SL_X) / (OV_PRE_W + OV_PRE_GAP);
    if (idx >= 0 && idx < 4) {
      ovValue = plOv == OV_DISPLAY ? OV_PRESETS_DISP[idx] : OV_PRESETS_LIGHT[idx];
      ovCommitBrightness();
      ovDrawValueAndSlider(false);
      ovDrawButtons(false);
    }
    return true;
  }

  if (y >= OV_BOT_Y && y < OV_BOT_Y + OV_BOT_H) {
    int n = ovBotCount();
    int hit = ovBotHit(x, n);
    if (hit == n - 1) {
      plCloseOverlay();
    } else if (hit == 1 && plOv == OV_DISPLAY) {
      ovWaitRelease = true;  // the menu stays open so it can be turned further
      setDisplayRotation((displayRotation + 1) % 4, true);
    } else if (hit == 1) {
      ovLoadColorFromLight();
      ovView = OVV_COLOR;
      pageDirty = true;
    } else if (plOv == OV_DISPLAY) {
      plCloseOverlay();
      plCalPending = true;
    } else if (ovLight >= 0) {
      HaItem& it = haSw[ovLight];
      bool on = ovLightOn();
      int code = haCallService("light", on ? "turn_off" : "turn_on", String("{\"entity_id\":\"") + it.id + "\"}");
      if (code == 200) it.state = on ? "off" : "on";
      it.nextMs = millis() + 900;
      ovDrawValueAndSlider(false);
      ovDrawButtons(false);
    }
    return true;
  }
  return true;
}

static String dispCardCache = "";
void drawDisplayCard(bool force) {
  String pct = String((displayBrightness * 100 + 127) / 255) + "%";
  drawWeatherStyleMetricSprite(cellX(3), cellY(3), CELL_W, CELL_H, "Display", pct, dispCardCache, force, "tap to adjust");
}

// =========================================================
// Touch calibration (blocking wizard)
// =========================================================
static bool tcReadPoint(int& rx, int& ry, unsigned long timeoutMs) {
  unsigned long t0 = millis();
  while (ts.touched()) {  // wait for release first
    if (millis() - t0 > timeoutMs) return false;
    delay(10);
  }
  delay(120);
  while (true) {
    if (millis() - t0 > timeoutMs) return false;
    if (!ts.touched()) {
      delay(10);
      continue;
    }
    delay(50);  // let the finger settle
    long sx = 0, sy = 0;
    int n = 0;
    unsigned long t1 = millis();
    while (ts.touched() && n < 24 && millis() - t1 < 1500) {
      TS_Point p = ts.getPoint();
      if (p.z >= 80 && p.z <= 4000) {
        sx += p.x;
        sy += p.y;
        n++;
      }
      delay(12);
    }
    if (n >= 4) {
      rx = sx / n;
      ry = sy / n;
      unsigned long t2 = millis();
      while (ts.touched() && millis() - t2 < 3000) delay(10);
      return true;
    }
  }
}

static void tcDrawTarget(int tx, int ty, int idx) {
  tft.fillScreen(COL_BG);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(COL_TEXT, COL_BG);
  tft.drawString("Touch calibration", SCREEN_W / 2, SCREEN_H / 2 - 30, 4);
  tft.setTextColor(COL_DIM, COL_BG);
  tft.drawString(String("Tap the cross precisely (") + String(idx + 1) + "/4)", SCREEN_W / 2, SCREEN_H / 2 + 5, 2);
  tft.drawString("Use a stylus or fingernail", SCREEN_W / 2, SCREEN_H / 2 + 25, 2);
  tft.setTextDatum(TL_DATUM);
  tft.drawFastHLine(tx - 12, ty, 25, COL_ACCENT);
  tft.drawFastVLine(tx, ty - 12, 25, COL_ACCENT);
  tft.drawCircle(tx, ty, 7, COL_ACCENT);
}

static void tcMessage(const char* line1, const char* line2) {
  tft.fillScreen(COL_BG);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(COL_TEXT, COL_BG);
  tft.drawString(line1, SCREEN_W / 2, SCREEN_H / 2 - 20, 4);
  tft.setTextColor(COL_DIM, COL_BG);
  tft.drawString(line2, SCREEN_W / 2, SCREEN_H / 2 + 15, 2);
  tft.setTextDatum(TL_DATUM);
  delay(1800);
}

static void runTouchCalibration() {
  const int TX[4] = {20, SCREEN_W - 20, SCREEN_W - 20, 20};
  const int TY[4] = {20, 20, SCREEN_H - 20, SCREEN_H - 20};
  int rx[4], ry[4];

  wakeDisplay();
  for (int i = 0; i < 4; i++) {
    tcDrawTarget(TX[i], TY[i], i);
    // store the point under its corner in the base frame (0 = top left, clockwise)
    int bx, by, px, py;
    screenToBase(TX[i], TY[i], bx, by);
    int corner = by < BASE_H / 2 ? (bx < BASE_W / 2 ? 0 : 1) : (bx < BASE_W / 2 ? 3 : 2);
    if (!tcReadPoint(px, py, 25000)) {
      tcMessage("Cancelled", "No touch detected - nothing changed");
      return;
    }
    rx[corner] = px;
    ry[corner] = py;
    tft.fillCircle(TX[i], TY[i], 5, COL_GREEN);
    delay(250);
  }

  // which raw axis follows the screen's x axis?
  bool swap = abs(ry[1] - ry[0]) > abs(rx[1] - rx[0]);
  float a[4], b[4];
  for (int i = 0; i < 4; i++) {
    a[i] = swap ? ry[i] : rx[i];
    b[i] = swap ? rx[i] : ry[i];
  }
  float left = (a[0] + a[3]) / 2.0f, right = (a[1] + a[2]) / 2.0f;
  float top = (b[0] + b[1]) / 2.0f, bottom = (b[2] + b[3]) / 2.0f;
  if (fabsf(right - left) < 400 || fabsf(bottom - top) < 400) {
    tcMessage("Failed", "Points too close - nothing changed");
    return;
  }

  // keep old values for automatic revert
  bool oValid = touchCalValid, oSwap = touchCalSwap;
  float oAX = touchCalAX, oBX = touchCalBX, oAY = touchCalAY, oBY = touchCalBY;

  touchCalSwap = swap;
  touchCalAX = 200.0f / (right - left);
  touchCalBX = 20.0f - touchCalAX * left;
  touchCalAY = 280.0f / (bottom - top);
  touchCalBY = 20.0f - touchCalAY * top;
  touchCalValid = true;

  // test screen: dots follow the finger, KEEP saves, timeout reverts
  const int kw = 120, kh = 44, kx = (SCREEN_W - kw) / 2, ky = SCREEN_H / 2 - 20;
  tft.fillScreen(COL_BG);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(COL_TEXT, COL_BG);
  tft.drawString("Test it: tap around", SCREEN_W / 2, 40, 2);
  tft.setTextColor(COL_DIM, COL_BG);
  tft.drawString("Dots should appear under your finger", SCREEN_W / 2, 60, 1);
  tft.fillRoundRect(kx, ky, kw, kh, 10, COL_ACCENT);
  tft.setTextColor(TFT_BLACK, COL_ACCENT);
  tft.drawString("KEEP", kx + kw / 2, ky + kh / 2, 4);
  tft.setTextDatum(TL_DATUM);

  unsigned long start = millis();
  int lastSecs = -1;
  bool kept = false;
  while (millis() - start < 15000) {
    int secs = 15 - (int)((millis() - start) / 1000);
    if (secs != lastSecs) {
      lastSecs = secs;
      tft.fillRect(SCREEN_W / 2 - 80, SCREEN_H - 40, 160, 20, COL_BG);
      tft.setTextDatum(MC_DATUM);
      tft.setTextColor(COL_DIM, COL_BG);
      tft.drawString(String("Reverts in ") + secs + " s", SCREEN_W / 2, SCREEN_H - 30, 2);
      tft.setTextDatum(TL_DATUM);
    }
    int x, y;
    if (readTouchXY(x, y)) {
      if (x >= kx && x < kx + kw && y >= ky && y < ky + kh) {
        kept = true;
        break;
      }
      tft.fillCircle(x, y, 3, COL_ACCENT);
    }
    delay(15);
  }

  if (kept) {
    prefs.putBool("tcValid", true);
    prefs.putBool("tcSwap", touchCalSwap);
    prefs.putFloat("tcAX", touchCalAX);
    prefs.putFloat("tcBX", touchCalBX);
    prefs.putFloat("tcAY", touchCalAY);
    prefs.putFloat("tcBY", touchCalBY);
    tcMessage("Saved", "New touch calibration is active");
  } else {
    touchCalValid = oValid;
    touchCalSwap = oSwap;
    touchCalAX = oAX;
    touchCalBX = oBX;
    touchCalAY = oAY;
    touchCalBY = oBY;
    tcMessage("Reverted", "Previous calibration restored");
  }
  while (ts.touched()) delay(10);
}

// =========================================================
// Smart page
// =========================================================
static int SM_SEG_Y = 40, SM_SEG_H = 24, SM_SEG_W = 110;
static int SM_TILE_Y0 = 70, SM_TILE_H = 62, SM_TILE_W = 108;
static const int SM_TILE_GAP = 6;

static String smSegCache = "";
static String smTileCache[6];
static int smPressTile = -1;
static unsigned long smPressMs = 0;
static int smUpCount = 0;

static void smTileRect(int i, int& x, int& y) {
  x = cellX(i);
  y = SM_TILE_Y0 + (i / CELL_COLS) * (SM_TILE_H + SM_TILE_GAP);
}

static void smDrawSegment(bool force) {
  String sig = String(smartShowSensors) + "|" + String(COL_ACCENT) + "|" + String(COL_PANEL);
  if (!force && sig == smSegCache) return;
  smSegCache = sig;

  const char* names[2] = {"Switches", "Sensors"};
  for (int i = 0; i < 2; i++) {
    int x = i == 0 ? 8 : 12 + SM_SEG_W;
    bool act = (i == 1) == smartShowSensors;
    uint16_t bg = act ? COL_ACCENT : COL_PANEL;
    tft.fillRoundRect(x, SM_SEG_Y, SM_SEG_W, SM_SEG_H, 8, bg);
    tft.drawRoundRect(x, SM_SEG_Y, SM_SEG_W, SM_SEG_H, 8, act ? COL_ACCENT : COL_STROKE);
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(act ? TFT_BLACK : COL_TEXT, bg);
    tft.drawString(names[i], x + SM_SEG_W / 2, SM_SEG_Y + SM_SEG_H / 2, 2);
  }
  tft.setTextDatum(TL_DATUM);
}

void drawSmartPageFull() {
  tft.fillScreen(COL_BG);
  drawTopBar("Smart Home");
  drawNavBar();

  smSegCache = "";
  plTopStatusCache = "";
  for (int i = 0; i < 6; i++) smTileCache[i] = "";

  if (!haConfigured()) plDrawSetupHint(8, CARD_Y, CARD_W, CARD_H, "your Home Assistant URL and token");

  pageDirty = false;
  lastDrawnPage = PAGE_SMART;
}

void updateSmartDynamic() {
  if (!haConfigured()) return;
  plDrawTopStatus(false);
  smDrawSegment(false);

  unsigned long now = millis();
  for (int i = 0; i < 6; i++) {
    int x, y;
    smTileRect(i, x, y);
    if (!smartShowSensors) {
      HaItem& it = haSw[i];
      if (it.id.length() == 0) {
        plDrawTile(x, y, SM_TILE_W, SM_TILE_H, String("Switch ") + String(i + 1), "", "", false, true, smTileCache[i], false);
        continue;
      }
      String small;
      String big = haSwitchText(it, small);
      bool active = haItemActive(it) || (it.flashUntil && (long)(it.flashUntil - now) > 0);
      plDrawTile(x, y, SM_TILE_W, SM_TILE_H, haItemTitle(it), big, small, active, false, smTileCache[i], false,
                 plDomain(it.id) == "light" ? haLightColor(it) : -1);
    } else {
      HaItem& it = haSn[i];
      if (it.id.length() == 0) {
        plDrawTile(x, y, SM_TILE_W, SM_TILE_H, String("Sensor ") + String(i + 1), "", "", false, true, smTileCache[i], false);
        continue;
      }
      plDrawTile(x, y, SM_TILE_W, SM_TILE_H, haItemTitle(it), haSensorBigValue(i, SM_TILE_W - 20),
                 haSensorSmallValue(i, SM_TILE_W - 20), false, false, smTileCache[i], false);
    }
  }
}

static void haActivateSwitch(int i) {
  HaItem& it = haSw[i];
  if (it.id.length() == 0) return;

  String d = plDomain(it.id);
  String svcDomain = "homeassistant";
  String svc = "toggle";
  bool toggles = true;

  if (d == "scene")                                { svcDomain = "scene"; svc = "turn_on"; toggles = false; }
  else if (d == "script")                          { svcDomain = "script"; svc = "turn_on"; toggles = false; }
  else if (d == "button" || d == "input_button")   { svcDomain = d; svc = "press"; toggles = false; }
  else if (d == "cover")                           { svcDomain = "cover"; svc = "toggle"; }
  else if (d == "lock")                            { svcDomain = "lock"; svc = it.state == "locked" ? "unlock" : "lock"; }
  else if (d == "media_player")                    { svcDomain = "media_player"; svc = "media_play_pause"; }

  it.flashUntil = millis() + 350;
  smTileCache[i] = "";
  updateSmartDynamic();

  int code = haCallService(svcDomain, svc, String("{\"entity_id\":\"") + it.id + "\"}");
  if (code == 200 && toggles) {
    if (it.state == "on") it.state = "off";
    else if (it.state == "off") it.state = "on";
    else if (it.state == "open") it.state = "closing";
    else if (it.state == "closed") it.state = "opening";
    else if (it.state == "locked") it.state = "unlocking";
    else if (it.state == "unlocked") it.state = "locking";
  }
  it.nextMs = millis() + 900;
  haDataChanged = true;
}

static bool handleSmartTouch(int x, int y) {
  if (y >= SCREEN_H - NAV_H || y < TOPBAR_H) return false;
  if (!haConfigured()) return true;

  if (y >= SM_SEG_Y && y < SM_SEG_Y + SM_SEG_H + 3) {
    bool wantSensors = x >= SCREEN_W / 2;
    if (wantSensors != smartShowSensors) {
      smartShowSensors = wantSensors;
      for (int i = 0; i < 6; i++) smTileCache[i] = "";
      updateSmartDynamic();
    }
    return true;
  }

  for (int i = 0; i < 6; i++) {
    int tx, ty;
    smTileRect(i, tx, ty);
    if (x >= tx && x < tx + SM_TILE_W && y >= ty && y < ty + SM_TILE_H) {
      if (!smartShowSensors && plDomain(haSw[i].id) == "light") {
        smPressTile = i;  // decided in pluginsTick: short tap = toggle, hold = dimmer
        smPressMs = millis();
        smUpCount = 0;
      } else if (!smartShowSensors) {
        haActivateSwitch(i);
      } else if (haSn[i].id.length()) {
        haSn[i].nextMs = 0;  // tap = refresh now
      }
      return true;
    }
  }
  return true;
}

// =========================================================
// Music page
// =========================================================
static int MU_INFO_Y = 40, MU_INFO_H = 110;
static int MU_COVER_X = 14, MU_COVER_Y = 46;
static int MU_TXT_X = 102, MU_TXT_W = 120, MU_TXT_H = 80, MU_TITLE_LINES = 2, MU_ARTIST_DY = 60;
static int MU_PROG_X = 18, MU_PROG_W = 204, MU_PROG_DY = 90;
static int MU_CTRL_X = 8, MU_CTRL_Y = 154, MU_CTRL_W = 224, MU_CTRL_H = 46;
static int MU_BTN_Y = 158, MU_BTN_H = 38, MU_BTN_W = 60;
static int MU_BTN_X[3] = {18, 90, 162};
static int MU_BOT_X = 8, MU_BOT_Y = 204, MU_BOT_W = 224, MU_BOT_H = 68;
static int MU_VROW_Y = 208, MU_VBTN_W = 40, MU_VMINUS_X = 16, MU_VPLUS_X = 184;
static const int MU_VROW_H = 28, MU_VBAR_H = 8;
static int MU_VBAR_X = 64, MU_VBAR_W = 86;
static int MU_DEV_X = 16, MU_DEV_Y = 242, MU_DEV_W = 208;
static const int MU_DEV_H = 26;
// device menu
static int MU_LIST_Y = 66, MU_LIST_W = 208, MU_LIST_H = 168;
static int MU_CLOSE_Y = 238, MU_CLOSE_H = 30;
static const int MU_LIST_X = 16, MU_ROW_H = 44, MU_ROW_GAP = 4;

// all plugin geometry that depends on the orientation
void pluginsApplyLayout() {
  bool l = isLandscape();

  OV_SL_W = SCREEN_W - 48;
  OV_SL_Y = l ? 94 : 112;
  OV_SL_H = l ? 26 : 30;
  OV_HIT_PAD = l ? 8 : 14;
  OV_TITLE_Y = l ? 43 : 48;
  OV_VAL_Y = l ? 74 : 86;
  OV_PRE_Y = l ? 130 : 166;
  OV_PRE_H = l ? 30 : 32;
  OV_PRE_W = (OV_SL_W - 3 * OV_PRE_GAP) / 4;
  OV_BOT_Y = l ? 168 : 214;
  OV_BOT_H = l ? 30 : 34;

  CV_HUE_Y = l ? 66 : 76;
  CV_SAT_Y = l ? 94 : 114;
  CV_TMP_Y = l ? 122 : 152;
  CV_BAR_H = l ? 16 : 26;
  CV_PREV_Y = l ? 51 : 56;
  CV_SW_Y = l ? 146 : 186;
  CV_SW_H = l ? 17 : 20;
  CV_SW_W = (OV_SL_W - 6 * CV_SW_GAP) / 7;

  SM_SEG_Y = l ? 38 : 40;
  SM_SEG_H = l ? 22 : 24;
  SM_SEG_W = (SCREEN_W - 20) / 2;
  SM_TILE_Y0 = l ? 65 : 70;
  SM_TILE_H = l ? 66 : 62;
  SM_TILE_W = CELL_W;

  MU_INFO_Y = l ? 38 : 40;
  MU_INFO_H = l ? 92 : 110;
  MU_COVER_Y = MU_INFO_Y + 6;
  MU_TXT_W = SCREEN_W - 18 - MU_TXT_X;
  MU_TXT_H = l ? 62 : 80;
  MU_TITLE_LINES = l ? 1 : 2;
  MU_ARTIST_DY = l ? 48 : 60;
  MU_PROG_X = l ? MU_TXT_X : 18;
  MU_PROG_W = SCREEN_W - 18 - MU_PROG_X;
  MU_PROG_DY = l ? 70 : 90;

  MU_CTRL_Y = l ? 136 : 154;
  MU_CTRL_W = l ? 132 : 224;
  MU_CTRL_H = l ? 68 : 46;
  MU_BTN_Y = MU_CTRL_Y + (l ? 8 : 4);
  MU_BTN_H = MU_CTRL_H - (l ? 16 : 8);
  MU_BTN_W = l ? 36 : 60;
  for (int i = 0; i < 3; i++) MU_BTN_X[i] = (l ? 14 : 18) + i * (l ? 42 : 72);

  MU_BOT_X = l ? 146 : 8;
  MU_BOT_Y = l ? 136 : 204;
  MU_BOT_W = SCREEN_W - 8 - MU_BOT_X;
  MU_VROW_Y = MU_BOT_Y + 4;
  MU_VBTN_W = l ? 32 : 40;
  MU_VMINUS_X = l ? 152 : 16;
  MU_VPLUS_X = l ? 274 : 184;
  MU_VBAR_X = l ? 190 : 64;
  MU_VBAR_W = l ? 44 : 86;
  MU_DEV_X = l ? 152 : 16;
  MU_DEV_W = l ? 154 : 208;
  MU_DEV_Y = MU_BOT_Y + 38;

  MU_LIST_Y = l ? 63 : 66;
  MU_LIST_W = SCREEN_W - 32;
  MU_LIST_H = l ? 105 : 168;
  MU_CLOSE_Y = l ? 172 : 238;
  MU_CLOSE_H = l ? 28 : 30;

  smSegCache = "";
  for (int i = 0; i < 6; i++) smTileCache[i] = "";
  dispCardCache = "";
  coverDrawnFor = "";
}

static String muInfoCache = "";
static String muProgCache = "";
static String muPlayCache = "";
static String muVolCache = "";
static String muDevCache = "";
static bool muDevMenu = false;

static bool muReady() {
  return haConfigured() && haMd.id.length() > 0;
}

static void muDrawButton(int idx, bool force) {
  bool playing = haMd.state == "playing";
  if (idx == 1) {
    String sig = String(playing) + "|" + String(COL_ACCENT);
    if (!force && sig == muPlayCache) return;
    muPlayCache = sig;
  }

  int bx = MU_BTN_X[idx];
  int by = MU_BTN_Y;
  uint16_t bg = idx == 1 ? COL_ACCENT : COL_PANEL_ALT;
  uint16_t fg = idx == 1 ? TFT_BLACK : COL_TEXT;
  tft.fillRoundRect(bx, by, MU_BTN_W, MU_BTN_H, 10, bg);
  tft.drawRoundRect(bx, by, MU_BTN_W, MU_BTN_H, 10, idx == 1 ? COL_ACCENT : COL_STROKE);

  int cx = bx + MU_BTN_W / 2;
  int cy = by + MU_BTN_H / 2;
  if (idx == 0) {          // previous
    tft.fillRect(cx - 11, cy - 8, 3, 17, fg);
    tft.fillTriangle(cx + 9, cy - 9, cx + 9, cy + 9, cx - 7, cy, fg);
  } else if (idx == 2) {   // next
    tft.fillRect(cx + 9, cy - 8, 3, 17, fg);
    tft.fillTriangle(cx - 9, cy - 9, cx - 9, cy + 9, cx + 7, cy, fg);
  } else if (playing) {    // pause
    tft.fillRect(cx - 8, cy - 10, 6, 21, fg);
    tft.fillRect(cx + 3, cy - 10, 6, 21, fg);
  } else {                 // play
    tft.fillTriangle(cx - 7, cy - 11, cx - 7, cy + 11, cx + 11, cy, fg);
  }
}

static void muDrawVolButtons() {
  int xs[2] = {MU_VMINUS_X, MU_VPLUS_X};
  for (int i = 0; i < 2; i++) {
    tft.fillRoundRect(xs[i], MU_VROW_Y, MU_VBTN_W, MU_VROW_H, 8, COL_PANEL_ALT);
    tft.drawRoundRect(xs[i], MU_VROW_Y, MU_VBTN_W, MU_VROW_H, 8, COL_STROKE);
    int cx = xs[i] + MU_VBTN_W / 2, cy = MU_VROW_Y + MU_VROW_H / 2;
    tft.fillRect(cx - 7, cy - 1, 15, 3, COL_TEXT);
    if (i == 1) tft.fillRect(cx - 1, cy - 7, 3, 15, COL_TEXT);
  }
}

static void muDrawCoverPlaceholder() {
  tft.fillRoundRect(MU_COVER_X, MU_COVER_Y, COVER_PX, COVER_PX, 8, COL_PANEL_ALT);
  int cx = MU_COVER_X + COVER_PX / 2, cy = MU_COVER_Y + COVER_PX / 2;
  tft.fillCircle(cx - 8, cy + 12, 7, COL_STROKE);
  tft.fillRect(cx - 2, cy - 18, 3, 30, COL_STROKE);
  tft.fillTriangle(cx + 1, cy - 18, cx + 14, cy - 10, cx + 1, cy - 8, COL_STROKE);
}

static void muDrawCover(bool force) {
  String key = plCoverKey(haMd.picture);
  String want;
  if (haMd.picture.length() == 0 || key == coverFailedFor) want = "-";
  else if (key == coverFor) want = coverFor;
  else if (force) want = coverFor.length() ? coverFor : String("-");  // still loading: keep the last one
  else return;

  if (!force && want == coverDrawnFor) return;
  coverDrawnFor = want;
  if (want == "-") muDrawCoverPlaceholder();
  else tft.pushImage(MU_COVER_X, MU_COVER_Y, COVER_PX, COVER_PX, coverBuf);
}

// device list: large rows, dragged with the finger, a tap (no drag) selects
static int muScroll = 0;         // pixels
static bool muListDown = false;  // finger is on the list
static bool muListMoved = false;
static int muListRow = -1;       // row under the finger, highlighted until it turns into a drag
static int muListStartY = 0, muListStartScroll = 0, muListY = 0;
static int muListUp = 0;

static int muScrollMax() {
  return max(0, haMd.sourceCount * MU_ROW_H - MU_ROW_GAP - MU_LIST_H);
}

static void muDrawList() {
  const int rowW = MU_LIST_W - 8;  // leaves room for the scroll bar
  muScroll = constrain(muScroll, 0, muScrollMax());

  // large font only if every name fits, so the rows look the same
  int font = 4;
  for (int i = 0; i < haMd.sourceCount; i++) {
    if (tft.textWidth(plAscii(haMd.sources[i].c_str()), 4) > rowW - 20) font = 2;
  }

  tft.setViewport(MU_LIST_X, MU_LIST_Y, MU_LIST_W, MU_LIST_H, false);
  int bottom = MU_LIST_Y;
  for (int i = 0; i < haMd.sourceCount; i++) {
    int y = MU_LIST_Y + i * MU_ROW_H - muScroll;
    bottom = y + MU_ROW_H;
    if (bottom <= MU_LIST_Y || y >= MU_LIST_Y + MU_LIST_H) continue;

    bool cur = haMd.sources[i] == haMd.source;
    bool pressed = i == muListRow && !muListMoved;
    uint16_t bg = cur ? COL_ACCENT : (pressed ? COL_STROKE : COL_PANEL_ALT);
    sprPlug.setColorDepth(16);
    sprPlug.createSprite(rowW, MU_ROW_H);
    sprPlug.fillSprite(COL_PANEL);
    sprPlug.fillRoundRect(0, 0, rowW, MU_ROW_H - MU_ROW_GAP, 9, bg);
    sprPlug.drawRoundRect(0, 0, rowW, MU_ROW_H - MU_ROW_GAP, 9, cur || pressed ? COL_ACCENT : COL_STROKE);
    String name = plAscii(haMd.sources[i].c_str());
    sprPlug.setTextDatum(ML_DATUM);
    sprPlug.setTextColor(cur ? TFT_BLACK : COL_TEXT, bg);
    sprPlug.drawString(plFit(name, font, rowW - 20), 10, (MU_ROW_H - MU_ROW_GAP) / 2, font);
    sprPlug.pushSprite(MU_LIST_X, y);
    sprPlug.deleteSprite();
  }
  if (bottom < MU_LIST_Y + MU_LIST_H) tft.fillRect(MU_LIST_X, bottom, MU_LIST_W, MU_LIST_Y + MU_LIST_H - bottom, COL_PANEL);

  // scroll bar
  int bx = MU_LIST_X + MU_LIST_W - 4;
  if (muScrollMax() > 0) {
    int total = muScrollMax() + MU_LIST_H;
    int barH = max(20, MU_LIST_H * MU_LIST_H / total);
    int barY = MU_LIST_Y + (MU_LIST_H - barH) * muScroll / muScrollMax();
    tft.fillRect(bx, MU_LIST_Y, 4, barY - MU_LIST_Y, COL_PANEL_ALT);
    tft.fillRect(bx, barY, 4, barH, COL_ACCENT);
    tft.fillRect(bx, barY + barH, 4, MU_LIST_Y + MU_LIST_H - barY - barH, COL_PANEL_ALT);
  }
  tft.resetViewport();
}

static void muOpenDeviceMenu() {
  muDevMenu = true;
  muListDown = false;
  muListRow = -1;
  muScroll = 0;
  for (int i = 0; i < haMd.sourceCount; i++) {
    // start with the current device in view
    if (haMd.sources[i] == haMd.source) muScroll = constrain(i * MU_ROW_H - MU_LIST_H / 2 + MU_ROW_H / 2, 0, muScrollMax());
  }
  pageDirty = true;
}

static void muDrawDeviceMenu() {
  drawCard(8, CARD_Y, CARD_W, CARD_H, true);
  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(COL_ACCENT, COL_PANEL);
  tft.drawString("Play on", 18, CARD_Y + 4, 2);

  if (haMd.sourceCount == 0) {
    drawWrappedTextLimited(18, MU_LIST_Y, SCREEN_W - 36, "No Spotify devices found. Open Spotify on your phone, PC or speaker first.",
                           2, COL_TEXT, COL_PANEL, 5);
  } else {
    muDrawList();
  }

  tft.fillRoundRect(16, MU_CLOSE_Y, SCREEN_W - 32, MU_CLOSE_H, 8, COL_PANEL_ALT);
  tft.drawRoundRect(16, MU_CLOSE_Y, SCREEN_W - 32, MU_CLOSE_H, 8, COL_STROKE);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(COL_TEXT, COL_PANEL_ALT);
  tft.drawString("Close", SCREEN_W / 2, MU_CLOSE_Y + MU_CLOSE_H / 2, 2);
  tft.setTextDatum(TL_DATUM);
}

static void muSelectSource(int i) {
  JsonDocument b;
  b["entity_id"] = haMd.id;
  b["source"] = haMd.sources[i];
  String body;
  serializeJson(b, body);
  if (haCallService("media_player", "select_source", body) == 200) haMd.source = haMd.sources[i];
  haMd.nextMs = millis() + 1500;
  muDevMenu = false;
  pageDirty = true;
}

// called from pluginsTick while a finger is on the list
static void muTrackList() {
  if (!muListDown) return;
  if (!muDevMenu || currentPage != PAGE_MUSIC || sleepOff || timerDoneDialogOpen) {
    muListDown = false;
    muListRow = -1;
    return;
  }

  int x, y;
  if (readTouchXY(x, y)) {
    muListUp = 0;
    lastInteractionMs = millis();
    muListY = (muListY + y) / 2;  // resistive touch jitters, smooth it a little
    int dy = muListY - muListStartY;
    if (!muListMoved && abs(dy) > 10) muListMoved = true;
    if (muListMoved) {
      int target = constrain(muListStartScroll - dy, 0, muScrollMax());
      if (abs(target - muScroll) >= 2) {
        muScroll = target;
        muDrawList();
      }
    }
    return;
  }

  if (++muListUp < 4) return;  // debounce the release
  int row = muListRow;
  bool tapped = !muListMoved;
  muListDown = false;
  muListRow = -1;
  if (tapped && row >= 0 && row < haMd.sourceCount) muSelectSource(row);
  else muDrawList();
}

void drawMusicPageFull() {
  if (lastDrawnPage != PAGE_MUSIC) muDevMenu = false;

  tft.fillScreen(COL_BG);
  drawTopBar("Music");
  drawNavBar();

  muInfoCache = "";
  muProgCache = "";
  muPlayCache = "";
  muVolCache = "";
  muDevCache = "";
  plTopStatusCache = "";

  if (!muReady()) {
    plDrawSetupHint(8, CARD_Y, CARD_W, CARD_H, haConfigured() ? "your Spotify media player" : "Home Assistant and your Spotify media player");
  } else if (muDevMenu) {
    muDrawDeviceMenu();
  } else {
    drawCard(8, MU_INFO_Y, CARD_W, MU_INFO_H, true);
    drawCard(MU_CTRL_X, MU_CTRL_Y, MU_CTRL_W, MU_CTRL_H, true);
    drawCard(MU_BOT_X, MU_BOT_Y, MU_BOT_W, MU_BOT_H, true);
    for (int i = 0; i < 3; i++) muDrawButton(i, true);
    muDrawVolButtons();
    muDrawCover(true);
  }

  pageDirty = false;
  lastDrawnPage = PAGE_MUSIC;
}

static float muCurrentPos() {
  if (isnan(haMd.pos)) return NAN;
  float p = haMd.pos;
  time_t now = time(nullptr);
  if (haMd.state == "playing" && haMd.posAt > 0 && now > 1700000000) p += (float)(now - haMd.posAt);
  if (!isnan(haMd.dur) && p > haMd.dur) p = haMd.dur;
  if (p < 0) p = 0;
  return p;
}

void updateMusicDynamic() {
  if (!muReady() || muDevMenu) return;
  plDrawTopStatus(false);
  muDrawCover(false);

  // --- track info (right of the cover) ---
  String stateTxt;
  uint16_t stateCol = COL_DIM;
  if (!haMd.known) stateTxt = "...";
  else if (haMd.state == "playing") { stateTxt = "Playing"; stateCol = COL_GREEN; }
  else if (haMd.state == "paused") stateTxt = "Paused";
  else stateTxt = plCap(haMd.state);

  String app = haMd.app.length() ? haMd.app : String("Spotify");
  app.toUpperCase();
  String title = haMd.title.length() ? haMd.title : String(haMd.known ? "Nothing playing" : "Loading...");

  String sig = app + "|" + title + "|" + haMd.artist + "|" + stateTxt + "|" + String(COL_ACCENT) + String(COL_TEXT);
  if (sig != muInfoCache) {
    muInfoCache = sig;
    tft.fillRect(MU_TXT_X - 2, MU_INFO_Y + 5, MU_TXT_W + 6, MU_TXT_H, COL_PANEL);
    tft.setTextDatum(TL_DATUM);
    tft.setTextColor(COL_ACCENT, COL_PANEL);
    tft.drawString(plFit(app, 1, 64), MU_TXT_X, MU_INFO_Y + 7, 1);
    tft.setTextDatum(TR_DATUM);
    tft.setTextColor(stateCol, COL_PANEL);
    tft.drawString(stateTxt, MU_TXT_X + MU_TXT_W, MU_INFO_Y + 7, 1);
    tft.setTextDatum(TL_DATUM);

    if (tft.textWidth(title, 4) <= MU_TXT_W) {
      tft.setTextColor(COL_TEXT, COL_PANEL);
      tft.drawString(title, MU_TXT_X, MU_INFO_Y + 22, 4);
    } else {
      String shown = MU_TITLE_LINES == 1 ? plFit(title, 2, MU_TXT_W) : title;
      drawWrappedTextLimited(MU_TXT_X, MU_INFO_Y + (MU_TITLE_LINES == 1 ? 26 : 20), MU_TXT_W, shown, 2, COL_TEXT, COL_PANEL, MU_TITLE_LINES);
    }
    tft.setTextColor(COL_DIM, COL_PANEL);
    tft.drawString(plFit(haMd.artist, 2, MU_TXT_W), MU_TXT_X, MU_INFO_Y + MU_ARTIST_DY, 2);
  }

  // --- progress ---
  float cur = muCurrentPos();
  String progSig = plMmss(cur) + "|" + plMmss(haMd.dur) + "|" + String(COL_ACCENT);
  if (progSig != muProgCache) {
    muProgCache = progSig;
    const int px = MU_PROG_X, pw = MU_PROG_W, py = MU_INFO_Y + MU_PROG_DY;
    tft.fillRect(px, py, pw, 17, COL_PANEL);
    tft.fillRoundRect(px, py, pw, 5, 2, COL_PANEL_ALT);
    if (!isnan(cur) && !isnan(haMd.dur) && haMd.dur > 0) {
      int fill = (int)(pw * cur / haMd.dur);
      if (fill > 0) tft.fillRoundRect(px, py, fill, 5, 2, COL_ACCENT);
    }
    tft.setTextColor(COL_DIM, COL_PANEL);
    tft.setTextDatum(TL_DATUM);
    tft.drawString(plMmss(cur), px, py + 8, 1);
    tft.setTextDatum(TR_DATUM);
    tft.drawString(plMmss(haMd.dur), px + pw, py + 8, 1);
    tft.setTextDatum(TL_DATUM);
  }

  // --- play/pause button ---
  muDrawButton(1, false);

  // --- volume ---
  int pct = isnan(haMd.vol) ? -1 : (int)(haMd.vol * 100.0f + 0.5f);
  String volSig = String(pct) + "|" + String(COL_ACCENT);
  if (volSig != muVolCache) {
    muVolCache = volSig;
    int barY = MU_VROW_Y + (MU_VROW_H - MU_VBAR_H) / 2;
    tft.fillRect(MU_VBAR_X - 2, MU_VROW_Y, MU_VPLUS_X - MU_VBAR_X - 2, MU_VROW_H, COL_PANEL);
    tft.fillRoundRect(MU_VBAR_X, barY, MU_VBAR_W, MU_VBAR_H, 4, COL_PANEL_ALT);
    if (pct > 0) tft.fillRoundRect(MU_VBAR_X, barY, max(6, MU_VBAR_W * pct / 100), MU_VBAR_H, 4, COL_ACCENT);
    tft.setTextDatum(ML_DATUM);
    tft.setTextColor(COL_TEXT, COL_PANEL);
    tft.drawString(pct < 0 ? String("--") : String(pct) + "%", MU_VBAR_X + MU_VBAR_W + 5, MU_VROW_Y + MU_VROW_H / 2, 2);
    tft.setTextDatum(TL_DATUM);
  }

  // --- "play on" device button ---
  String dev = haMd.source.length() ? plAscii(haMd.source.c_str()) : String("choose device");
  String devSig = dev + "|" + String(COL_ACCENT);
  if (devSig != muDevCache) {
    muDevCache = devSig;
    tft.fillRoundRect(MU_DEV_X, MU_DEV_Y, MU_DEV_W, MU_DEV_H, 8, COL_PANEL_ALT);
    tft.drawRoundRect(MU_DEV_X, MU_DEV_Y, MU_DEV_W, MU_DEV_H, 8, COL_STROKE);
    tft.setTextDatum(ML_DATUM);
    tft.setTextColor(COL_DIM, COL_PANEL_ALT);
    tft.drawString("Play on", MU_DEV_X + 8, MU_DEV_Y + MU_DEV_H / 2, 2);
    int lw = tft.textWidth("Play on ", 2);
    tft.setTextColor(COL_TEXT, COL_PANEL_ALT);
    tft.drawString(plFit(dev, 2, MU_DEV_W - 28 - lw), MU_DEV_X + 8 + lw, MU_DEV_Y + MU_DEV_H / 2, 2);
    int ax = MU_DEV_X + MU_DEV_W - 12, ay = MU_DEV_Y + MU_DEV_H / 2;
    tft.fillTriangle(ax - 4, ay - 5, ax - 4, ay + 5, ax + 2, ay, COL_ACCENT);
    tft.setTextDatum(TL_DATUM);
  }
}

static void muSetVolume(float v) {
  v = constrain(v, 0.0f, 1.0f);
  char buf[16];
  snprintf(buf, sizeof(buf), "%.2f", v);
  int code = haCallService("media_player", "volume_set",
                           String("{\"entity_id\":\"") + haMd.id + "\",\"volume_level\":" + buf + "}");
  if (code == 200) haMd.vol = v;
  haMd.nextMs = millis() + 1200;
  haDataChanged = true;
}

static bool handleMusicTouch(int x, int y) {
  if (y >= SCREEN_H - NAV_H || y < TOPBAR_H) return false;
  if (!muReady()) return true;

  // device picker: the list itself is handled in muTrackList()
  if (muDevMenu) {
    if (y >= MU_CLOSE_Y - 3) {
      muDevMenu = false;
      pageDirty = true;
    } else if (haMd.sourceCount && y >= MU_LIST_Y && y < MU_LIST_Y + MU_LIST_H) {
      muListDown = true;
      muListMoved = false;
      muListUp = 0;
      muListStartY = muListY = y;
      muListStartScroll = muScroll;
      int off = y - MU_LIST_Y + muScroll;
      muListRow = off / MU_ROW_H;
      if (muListRow >= haMd.sourceCount || off % MU_ROW_H >= MU_ROW_H - MU_ROW_GAP) muListRow = -1;
      muDrawList();
    }
    return true;
  }

  String body = String("{\"entity_id\":\"") + haMd.id + "\"}";

  if (x >= MU_CTRL_X && x < MU_CTRL_X + MU_CTRL_W && y >= MU_CTRL_Y && y < MU_CTRL_Y + MU_CTRL_H) {
    int idx = constrain((x - MU_CTRL_X) * 3 / MU_CTRL_W, 0, 2);
    const char* svc = idx == 0 ? "media_previous_track" : (idx == 1 ? "media_play_pause" : "media_next_track");
    int code = haCallService("media_player", svc, body);
    if (code == 200 && idx == 1) {
      haMd.pos = muCurrentPos();
      haMd.posAt = time(nullptr);
      haMd.state = haMd.state == "playing" ? "paused" : "playing";
    }
    haMd.nextMs = millis() + (idx == 1 ? 800 : 1200);
    haDataChanged = true;
    return true;
  }

  if (x < MU_BOT_X) return true;

  if (y >= MU_BOT_Y && y < MU_DEV_Y - 2) {
    float cur = isnan(haMd.vol) ? 0.3f : haMd.vol;
    if (x < MU_VMINUS_X + MU_VBTN_W + 4) muSetVolume(cur - 0.05f);
    else if (x >= MU_VPLUS_X - 4) muSetVolume(cur + 0.05f);
    else if (x >= MU_VBAR_X - 4 && x <= MU_VBAR_X + MU_VBAR_W + 4) muSetVolume((float)(x - MU_VBAR_X) / (float)MU_VBAR_W);
    return true;
  }

  if (y >= MU_DEV_Y - 2 && y < MU_BOT_Y + MU_BOT_H) {
    haPollMedia();  // fresh device list
    muOpenDeviceMenu();
    return true;
  }

  return true;
}

// =========================================================
// Calendar page + home widget
// =========================================================
static String calPageCache = "";

void drawCalendarPageFull() {
  tft.fillScreen(COL_BG);
  drawTopBar("Calendar");
  drawNavBar();
  calPageCache = "";
  plTopStatusCache = "";

  if (!calConfigured()) plDrawSetupHint(8, CARD_Y, CARD_W, CARD_H, haConfigured() ? "a calendar entity" : "Home Assistant and a calendar entity");
  else drawCard(8, CARD_Y, CARD_W, CARD_H, true);

  pageDirty = false;
  lastDrawnPage = PAGE_CAL;
}

void updateCalendarDynamic() {
  if (!calConfigured()) return;
  plDrawTopStatus(false);

  time_t now = time(nullptr);
  String sig = String(calKnown) + calError + String(ymdFromLocal(now)) + String(calCount) + String(COL_ACCENT) + String(COL_TEXT);
  for (int i = 0; i < calCount; i++) sig += String((long)calEvents[i].start) + calEvents[i].title + calTimeLabel(calEvents[i]);
  if (sig == calPageCache) return;
  calPageCache = sig;

  tft.fillRect(14, 46, SCREEN_W - 28, CARD_H - 12, COL_PANEL);
  tft.setTextDatum(TL_DATUM);
  int y = 52;

  if (!calKnown) {
    tft.setTextColor(COL_DIM, COL_PANEL);
    tft.drawString("Loading...", 18, y, 2);
    return;
  }
  if (calCount == 0) {
    tft.setTextColor(calError.length() ? COL_RED : COL_DIM, COL_PANEL);
    tft.drawString(calError.length() ? calError : String("No events in the next 7 days"), 18, y, 2);
    return;
  }

  const int bottom = CARD_Y + CARD_H - 4;
  String lastDay = "";
  for (int i = 0; i < calCount; i++) {
    const CalEvent& e = calEvents[i];
    String day = calDayLabel(e.start < now ? now : e.start, false);
    if (day != lastDay) {
      if (lastDay.length()) y += 4;
      if (y + 36 > bottom) break;
      tft.setTextColor(COL_ACCENT, COL_PANEL);
      tft.drawString(day, 18, y, 2);
      y += 18;
      lastDay = day;
    }
    if (y + 18 > bottom) break;
    String tl = calTimeLabel(e);
    tft.setTextColor(tl == "Now" ? COL_GREEN : COL_DIM, COL_PANEL);
    tft.drawString(tl, 18, y, 2);
    tft.setTextColor(COL_TEXT, COL_PANEL);
    tft.drawString(plFit(e.title, 2, SCREEN_W - 18 - 84), 84, y, 2);
    y += 18;
  }
}

void drawCalendarHomeWidget(int x, int y, int w, int h, String& cache, bool force) {
  String label, title;
  bool now_ = false;
  if (!calConfigured()) {
    label = "Calendar";
    title = "Setup: /smart";
  } else if (!calKnown) {
    label = "Next event";
    title = "Loading...";
  } else if (calCount == 0) {
    label = "Calendar";
    title = calError.length() ? calError : String("No events");
  } else {
    const CalEvent& e = calEvents[0];
    time_t now = time(nullptr);
    String tl = calTimeLabel(e);
    now_ = tl == "Now";
    String day = calDayLabel(e.start < now ? now : e.start, true);
    if (now_) label = "Now";
    else if (e.allDay) label = day == "Today" ? String("Today") : day + " all day";
    else label = day + " " + tl;
    title = e.title;
  }

  String sig = label + "|" + title + "|" + String(COL_ACCENT) + "|" + String(COL_PANEL) + "|" + String(COL_TEXT);
  if (!force && sig == cache) return;
  cache = sig;

  String l1, l2;
  plWrap2(title, 2, w - 20, l1, l2);

  makeSpriteCard(sprPlug, w, h, true);
  sprPlug.setTextDatum(TL_DATUM);
  sprPlug.setTextColor(now_ ? COL_GREEN : COL_ACCENT, COL_PANEL);
  sprPlug.drawString(plFit(label, 2, w - 20), 10, 8, 2);
  sprPlug.setTextColor(COL_TEXT, COL_PANEL);
  sprPlug.drawString(l1, 10, 30, 2);
  if (l2.length()) sprPlug.drawString(l2, 10, 47, 2);
  pushSpriteAndDelete(sprPlug, x, y);
}

static bool handleCalendarTouch(int x, int y) {
  if (y >= SCREEN_H - NAV_H || y < TOPBAR_H) return false;
  if (calConfigured()) calNextMs = 0;  // tap = refresh
  (void)x;
  return true;
}

bool handlePluginTouch(int x, int y) {
  if (plOv != OV_NONE) return handleOverlayTouch(x, y);
  if (currentPage == PAGE_SMART) return handleSmartTouch(x, y);
  if (currentPage == PAGE_MUSIC) return handleMusicTouch(x, y);
  if (currentPage == PAGE_CAL) return handleCalendarTouch(x, y);
  return false;
}

// =========================================================
// Polling scheduler (one job per tick)
// =========================================================
static HaItem* plPickDue(HaItem* arr, int n, const bool* wanted) {
  HaItem* best = nullptr;
  for (int i = 0; i < n; i++) {
    if (wanted && !wanted[i]) continue;
    if (arr[i].id.length() == 0) continue;
    if (!plTimeReached(arr[i].nextMs)) continue;
    if (!best || (long)(arr[i].nextMs - best->nextMs) < 0) best = &arr[i];
  }
  return best;
}

void pluginsTick() {
  bool online = wifiEnabled && WiFi.status() == WL_CONNECTED;

  if (online && !mdnsStarted) {
    mdnsStarted = MDNS.begin("deskbuddy");
    if (mdnsStarted) MDNS.addService("http", "tcp", 80);
  }

  // touch calibration requested (Info page or web)
  if (plCalPending) {
    plCalPending = false;
    runTouchCalibration();
    lastInteractionMs = millis();
    pageDirty = true;
    return;
  }

  // light tile: short tap toggles, holding opens the dimmer
  if (smPressTile >= 0) {
    int x, y;
    bool down = readTouchXY(x, y);
    if (down) {
      smUpCount = 0;
      if (millis() - smPressMs >= 500) {
        int i = smPressTile;
        smPressTile = -1;
        if (currentPage == PAGE_SMART) plOpenDimmer(i);
      }
    } else if (++smUpCount >= 3) {
      int i = smPressTile;
      smPressTile = -1;
      if (currentPage == PAGE_SMART) haActivateSwitch(i);
    }
  }

  if (plOv != OV_NONE && !sleepOff) ovTrackDrag();
  muTrackList();

  // end of tap highlight
  for (int i = 0; i < HA_SW_COUNT; i++) {
    if (haSw[i].flashUntil && plTimeReached(haSw[i].flashUntil)) {
      haSw[i].flashUntil = 0;
      haDataChanged = true;
    }
  }

  if (haConfigured() && online && !sleepOff && plTimeReached(haNextPollMs)) {
    bool polled = false;

    bool homeWantsCal = false;
    bool wantedSn[HA_SN_COUNT] = {false};
    for (int s = 0; s < HOME_SLOT_COUNT; s++) {
      if (homeWidgetSlots[s] == HOME_WIDGET_CAL) homeWantsCal = true;
      int k = (int)homeWidgetSlots[s] - (int)HOME_WIDGET_HA1;
      if (k >= 0 && k < 4) wantedSn[k] = true;
    }

    bool calWanted = calConfigured() && (currentPage == PAGE_CAL || (currentPage == PAGE_HOME && homeWantsCal));
    if (calWanted && plTimeReached(calNextMs)) {
      calFetch();
      polled = true;
    } else if (currentPage == PAGE_SMART) {
      HaItem* it = smartShowSensors ? plPickDue(haSn, HA_SN_COUNT, nullptr) : plPickDue(haSw, HA_SW_COUNT, nullptr);
      if (it) {
        haPollItem(*it, smartShowSensors ? 10000 : 4000);
        polled = true;
      }
    } else if (currentPage == PAGE_MUSIC && haMd.id.length()) {
      String key = plCoverKey(haMd.picture);
      if (!muDevMenu && plTimeReached(haMd.nextMs)) {
        haPollMedia();
        polled = true;
      } else if (!muDevMenu && haMd.picture.length() && key != coverFor && key != coverFailedFor) {
        if (haFetchCover(haMd.picture)) coverFor = key;
        else coverFailedFor = key;
        haDataChanged = true;
        polled = true;
      }
    } else if (currentPage == PAGE_HOME) {
      HaItem* it = plPickDue(haSn, HA_SN_COUNT, wantedSn);
      if (it) {
        haPollItem(*it, 20000);
        polled = true;
      }
    }

    if (polled && plTimeReached(haNextPollMs)) haNextPollMs = millis() + 120;
  }

  // error banner timeout needs a redraw too
  static bool errShown = false;
  bool errNow = !plTimeReached(haErrorUntil);
  if (errNow != errShown) {
    errShown = errNow;
    haDataChanged = true;
  }

  if (haDataChanged && !pageDirty && lastDrawnPage == currentPage && !sleepOff && !timerDoneDialogOpen) {
    haDataChanged = false;
    if (plOv != OV_NONE) updatePluginOverlay();
    else if (currentPage == PAGE_SMART) updateSmartDynamic();
    else if (currentPage == PAGE_MUSIC) updateMusicDynamic();
    else if (currentPage == PAGE_CAL) updateCalendarDynamic();
  }
}

// =========================================================
// Web configuration (/smart)
// =========================================================
static void plWebHead(String& p, const char* title) {
  p += "<!doctype html><html><head><meta charset='utf-8'>";
  p += "<meta name='viewport' content='width=device-width,initial-scale=1'><title>";
  p += title;
  p += "</title><style>";
  p += ":root{color-scheme:dark}body{margin:0;background:linear-gradient(180deg,#0b1018 0%,#111827 100%);color:#edf2f7;font-family:system-ui,sans-serif}";
  p += "main{max-width:760px;margin:0 auto;padding:22px 16px 48px}h1{font-size:24px;margin:0 0 4px}p.sub{color:#94a3b8;margin:0 0 18px}";
  p += ".panel{background:#171b22;border:1px solid #2d3748;border-radius:18px;padding:18px;margin:0 0 14px}";
  p += ".panel h2{font-size:15px;margin:0 0 4px;color:#38bdf8}.panel p{color:#94a3b8;font-size:13px;margin:0 0 10px}";
  p += "label{display:block;font-size:12px;color:#94a3b8;margin:10px 0 4px}";
  p += "input{width:100%;box-sizing:border-box;background:#0f141b;border:1px solid #2d3748;color:#edf2f7;border-radius:10px;padding:10px 11px;font:inherit}";
  p += ".row{display:grid;grid-template-columns:1.5fr 1fr;gap:8px}.row label{margin-top:8px}";
  p += "button,.btn{display:inline-block;margin:6px 10px 0 0;background:#38bdf8;border:none;color:#001018;padding:12px 18px;border-radius:12px;font:inherit;font-weight:800;cursor:pointer;text-decoration:none}";
  p += ".btn.alt{background:#1f2937;color:#edf2f7;border:1px solid #2d3748}";
  p += ".msg{padding:10px 12px;border-radius:12px;margin:0 0 14px;background:#0f2a1a;border:1px solid #166534}";
  p += "code{background:#0f141b;padding:1px 5px;border-radius:6px}a{color:#38bdf8}";
  p += "ul{list-style:none;padding:0;margin:0}li{padding:8px 0;border-bottom:1px solid #2d3748}.ok{color:#4ade80}.bad{color:#f87171}";
  p += "</style></head><body><main>";
}

static void plEntityRow(String& p, const char* idName, const char* lblName, int i, const String& id, const String& lbl,
                        const char* placeholder) {
  p += "<div class='row'><div><label>#";
  p += String(i + 1);
  p += " Entity</label><input name='";
  p += idName;
  p += String(i);
  p += "' value=\"";
  p += htmlEscape(id);
  p += "\" placeholder='";
  p += placeholder;
  p += "' autocapitalize='off' spellcheck='false'></div><div><label>Label (optional)</label><input name='";
  p += lblName;
  p += String(i);
  p += "' maxlength='24' value=\"";
  p += htmlEscape(lbl);
  p += "\"></div></div>";
}

static void handleSmartPage() {
  String p;
  p.reserve(10000);
  plWebHead(p, "Deskbuddy Smart Home");

  p += "<h1>Smart Home &amp; Spotify</h1><p class='sub'>Home Assistant connection for the Smart, Music and Calendar pages. <a href='/'>&larr; Back</a></p>";
  if (server.hasArg("saved")) p += "<div class='msg'>Saved. The display picks up the changes right away.</div>";

  p += "<form method='POST' action='/smart/save'>";

  p += "<div class='panel'><h2>Home Assistant</h2><p>Create a token in HA under <b>Profile &rarr; Security &rarr; Long-lived access tokens</b>.</p>";
  p += "<label>URL</label><input name='haUrl' value=\"";
  p += htmlEscape(haUrl);
  p += "\" placeholder='https://ha.example.com' autocapitalize='off' spellcheck='false'>";
  p += "<label>Long-lived access token</label><input type='password' name='haToken' autocomplete='off' placeholder='";
  p += haToken.length() ? "Saved - leave empty to keep" : "Paste token here";
  p += "'></div>";

  p += "<div class='panel'><h2>Switches</h2><p>Lights, switches, scenes, scripts, covers, locks, buttons, input_boolean. Tap on the display toggles / runs them.</p>";
  for (int i = 0; i < HA_SW_COUNT; i++) plEntityRow(p, "sw", "swl", i, haSw[i].id, haSw[i].label, "light.living_room");
  p += "</div>";

  p += "<div class='panel'><h2>Sensors</h2><p>Any entity with a state, e.g. <code>sensor.office_temperature</code>. Sensors 1-4 can also be placed on the Home screen (main settings &rarr; Home widgets).</p>";
  for (int i = 0; i < HA_SN_COUNT; i++) plEntityRow(p, "sn", "snl", i, haSn[i].id, haSn[i].label, "sensor.office_temperature");
  p += "</div>";

  p += "<div class='panel'><h2>Spotify</h2><p>The media player from the Home Assistant Spotify integration.</p>";
  p += "<label>Media player entity</label><input name='media' value=\"";
  p += htmlEscape(haMd.id);
  p += "\" placeholder='media_player.spotify_yourname' autocapitalize='off' spellcheck='false'></div>";

  p += "<div class='panel'><h2>Calendar</h2><p>Up to three HA calendar entities, merged into one list (next 7 days). Add the \"Next event\" widget to the Home screen in the main settings.</p>";
  for (int i = 0; i < HA_CAL_COUNT; i++) {
    p += "<label>Calendar ";
    p += String(i + 1);
    p += "</label><input name='cal";
    p += String(i);
    p += "' value=\"";
    p += htmlEscape(haCal[i]);
    p += "\" placeholder='calendar.family' autocapitalize='off' spellcheck='false'>";
  }
  p += "</div>";

  p += "<button type='submit'>Save</button><a class='btn alt' href='/smart/test'>Test connection</a>";
  p += "<a class='btn alt' href='/update'>Firmware update</a>";
  p += "</form>";

  p += "<div class='panel' style='margin-top:14px'><h2>Touch screen</h2><p>Calibration runs on the display: tap the four crosses, then press KEEP on the test screen (otherwise it reverts after 15 s). ";
  p += touchCalValid ? "A custom calibration is active." : "Factory values are active.";
  p += "</p><form method='POST' action='/touchcal' style='display:inline'><button type='submit'>Calibrate on display</button></form>";
  p += "<form method='POST' action='/touchcal/reset' style='display:inline'><button class='btn alt' type='submit'>Reset to factory</button></form></div>";
  p += "</main></body></html>";

  server.send(200, "text/html; charset=utf-8", p);
}

static void handleSmartSave() {
  String url = server.hasArg("haUrl") ? plCleanUrl(server.arg("haUrl")) : haUrl;
  prefs.putString("haUrl", url);

  if (server.hasArg("haToken")) {
    String tok = server.arg("haToken");
    tok.trim();
    if (tok.length() > 0) prefs.putString("haToken", tok);
  }

  for (int i = 0; i < HA_SW_COUNT; i++) {
    String k = String("sw") + i, kl = String("swl") + i;
    if (server.hasArg(k)) prefs.putString((String("haSw") + i).c_str(), plCleanEntity(server.arg(k)));
    if (server.hasArg(kl)) {
      String l = server.arg(kl);
      l.trim();
      prefs.putString((String("haSwL") + i).c_str(), plAscii(l.substring(0, 24).c_str()));
    }
  }
  for (int i = 0; i < HA_SN_COUNT; i++) {
    String k = String("sn") + i, kl = String("snl") + i;
    if (server.hasArg(k)) prefs.putString((String("haSn") + i).c_str(), plCleanEntity(server.arg(k)));
    if (server.hasArg(kl)) {
      String l = server.arg(kl);
      l.trim();
      prefs.putString((String("haSnL") + i).c_str(), plAscii(l.substring(0, 24).c_str()));
    }
  }
  for (int i = 0; i < HA_CAL_COUNT; i++) {
    String k = String("cal") + i;
    if (server.hasArg(k)) prefs.putString((String("haCal") + i).c_str(), plCleanEntity(server.arg(k)));
  }
  if (server.hasArg("media")) prefs.putString("haMedia", plCleanEntity(server.arg("media")));

  pluginsLoadSettings();
  pageDirty = true;
  clearHomeSlotCaches();

  server.sendHeader("Location", "/smart?saved=1");
  server.send(303);
}

static void plTestLine(String& p, const String& what, const String& id) {
  JsonDocument doc;
  int code = haFetchState(id, doc);
  p += "<li>";
  p += htmlEscape(what);
  p += " <code>";
  p += htmlEscape(id);
  p += "</code> &mdash; ";
  if (code == 200) {
    p += "<span class='ok'>OK: ";
    p += htmlEscape(String(doc["state"] | ""));
    p += "</span>";
  } else if (code == 404) {
    p += "<span class='bad'>entity not found</span>";
  } else {
    p += "<span class='bad'>error ";
    p += String(code);
    p += "</span>";
  }
  p += "</li>";
}

static void handleSmartTest() {
  String p;
  p.reserve(5000);
  plWebHead(p, "Deskbuddy HA test");
  p += "<h1>Connection test</h1><p class='sub'><a href='/smart'>&larr; Back to settings</a></p><div class='panel'><ul>";

  if (!haConfigured()) {
    p += "<li class='bad'>URL or token missing.</li>";
  } else {
    String body;
    int code = haRequest("GET", "/api/", "", &body);
    p += "<li>API <code>";
    p += htmlEscape(haUrl);
    p += "</code> &mdash; ";
    if (code == 200) p += "<span class='ok'>connected</span>";
    else if (code == 401) p += "<span class='bad'>token rejected (401)</span>";
    else if (code < 0) p += "<span class='bad'>not reachable (" + String(code) + ")</span>";
    else p += "<span class='bad'>HTTP " + String(code) + "</span>";
    p += "</li>";

    if (code == 200) {
      for (int i = 0; i < HA_SW_COUNT; i++) if (haSw[i].id.length()) plTestLine(p, String("Switch ") + (i + 1), haSw[i].id);
      for (int i = 0; i < HA_SN_COUNT; i++) if (haSn[i].id.length()) plTestLine(p, String("Sensor ") + (i + 1), haSn[i].id);
      if (haMd.id.length()) plTestLine(p, "Spotify", haMd.id);
      for (int i = 0; i < HA_CAL_COUNT; i++) if (haCal[i].length()) plTestLine(p, String("Calendar ") + (i + 1), haCal[i]);
    }
  }

  p += "</ul></div></main></body></html>";
  server.send(200, "text/html; charset=utf-8", p);
}

static void handleInfo() {
  const esp_partition_t* run = esp_ota_get_running_partition();
  const esp_partition_t* next = esp_ota_get_next_update_partition(nullptr);
  String t;
  t += "running: ";
  t += run ? String(run->label) + " @0x" + String(run->address, HEX) + " size 0x" + String(run->size, HEX) : String("?");
  t += "\nota target: ";
  t += next ? String(next->label) + " @0x" + String(next->address, HEX) + " size 0x" + String(next->size, HEX) : String("none");
  t += "\nsketch: " + String(ESP.getSketchSize()) + " bytes";
  t += "\nfree heap: " + String(ESP.getFreeHeap()) + " (largest block " + String(ESP.getMaxAllocHeap()) + ")";
  t += "\nuptime: " + String(millis() / 1000) + " s\n";
  server.send(200, "text/plain", t);
}

// Screenshot of the display as BMP, read back from the panel (login = update login)
static void handleScreenshot() {
  if (!server.authenticate(OTA_USER, OTA_PASS)) return server.requestAuthentication();
  const int W = SCREEN_W, H = SCREEN_H;
  const uint32_t rowBytes = W * 3;  // 720 or 960, both a multiple of 4
  const uint32_t fileSize = 54 + rowBytes * H;
  uint8_t hdr[54] = {'B', 'M'};
  auto put32 = [&](int at, uint32_t v) { hdr[at] = v; hdr[at + 1] = v >> 8; hdr[at + 2] = v >> 16; hdr[at + 3] = v >> 24; };
  put32(2, fileSize);
  put32(10, 54);
  put32(14, 40);
  put32(18, W);
  put32(22, H);
  hdr[26] = 1;
  hdr[28] = 24;
  put32(34, rowBytes * H);

  server.setContentLength(fileSize);
  server.sendHeader("Content-Disposition", "inline; filename=deskbuddy.bmp");
  server.send(200, "image/bmp", "");
  WiFiClient c = server.client();
  c.write(hdr, sizeof(hdr));

  static uint16_t line[BASE_H];
  static uint8_t rr[BASE_H], gg[BASE_H], bb[BASE_H];
  static uint8_t out[BASE_H * 3];
  for (int y = H - 1; y >= 0; y--) {  // BMP rows are stored bottom-up
    tft.readRect(0, y, W, 1, line);
    for (int x = 0; x < W; x++) {
      uint16_t v = (line[x] >> 8) | (line[x] << 8);
      rr[x] = (v >> 8) & 0xF8;
      gg[x] = (v >> 3) & 0xFC;
      bb[x] = (v << 3) & 0xF8;
    }
    // this panel returns the colour bytes shifted by one byte, undo that
    for (int x = 0; x < W; x++) {
      out[x * 3 + 0] = x + 1 < W ? rr[x + 1] : rr[x];  // B
      out[x * 3 + 1] = bb[x];                           // G
      out[x * 3 + 2] = gg[x];                           // R
    }
    c.write(out, rowBytes);
  }
}

// Remote navigation, handy for screenshots: /goto?page=smart&tab=sensors&ov=dimmer&key=0
static void handleGoto() {
  if (!server.authenticate(OTA_USER, OTA_PASS)) return server.requestAuthentication();
  String pg = server.arg("page");
  if (pg == "home") currentPage = PAGE_HOME;
  else if (pg == "weather") currentPage = PAGE_WEATHER;
  else if (pg == "cal") currentPage = PAGE_CAL;
  else if (pg == "smart") currentPage = PAGE_SMART;
  else if (pg == "music") currentPage = PAGE_MUSIC;
  else if (pg == "notes") currentPage = PAGE_NOTES;
  else if (pg == "info") currentPage = PAGE_STATUS;

  if (server.hasArg("rot")) setDisplayRotation(server.arg("rot").toInt(), server.arg("save") == "1");
  if (server.hasArg("tab")) smartShowSensors = server.arg("tab") == "sensors";

  plCloseOverlay();
  muDevMenu = false;
  String ov = server.arg("ov");
  int key = server.hasArg("key") ? server.arg("key").toInt() : 0;
  if ((ov == "dimmer" || ov == "color") && key >= 0 && key < HA_SW_COUNT) {
    plOpenDimmer(key);
    ovWaitRelease = false;
    if (ov == "color") {
      ovLoadColorFromLight();
      ovView = OVV_COLOR;
    }
  } else if (ov == "display") {
    openDisplayOverlay();
    ovWaitRelease = false;
  } else if (ov == "devices" && currentPage == PAGE_MUSIC) {
    muOpenDeviceMenu();
    if (server.hasArg("scroll")) muScroll = server.arg("scroll").toInt();
  }

  wakeDisplay();
  lastInteractionMs = millis();
  pageDirty = true;
  server.send(200, "text/plain", "ok\n");
}

void pluginsSetupWeb() {
  server.on("/info", HTTP_GET, handleInfo);
  server.on("/screenshot.bmp", HTTP_GET, handleScreenshot);
  server.on("/goto", HTTP_GET, handleGoto);
  server.on("/smart", HTTP_GET, handleSmartPage);
  server.on("/smart/save", HTTP_POST, handleSmartSave);
  server.on("/smart/test", HTTP_GET, handleSmartTest);
  server.on("/touchcal", HTTP_POST, []() {
    plCloseOverlay();
    plCalPending = true;
    server.sendHeader("Location", "/smart");
    server.send(303);
  });
  server.on("/touchcal/reset", HTTP_POST, []() {
    touchCalValid = false;
    prefs.putBool("tcValid", false);
    server.sendHeader("Location", "/smart");
    server.send(303);
  });
  plUpdater.setup(&server, "/update", OTA_USER, OTA_PASS);
}
