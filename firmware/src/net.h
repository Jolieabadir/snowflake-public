// Everything that needs WiFi, kept off the drawing loop: it runs as its own task so a slow network never freezes the screen.
//   - WiFi setup page (the snowflake becomes a hotspot called "Snowflake"; you pick a network on your phone)
//   - up to three remembered networks (home, phone hotspot, ...)
//   - messages in and hearts out, through a Telegram bot
//   - New York weather (open-meteo.com, no account needed) and the time
#pragma once
#include <Arduino.h>
#include <WiFi.h>
#include <WiFiMulti.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <WiFiManager.h>
#include <ArduinoJson.h>
#include <LittleFS.h>
#include "core/jpegfit.h"
#include <time.h>
#include "config.h"

struct NetState {
  bool hasNetworks = false, hasBot = false, paired = false;
  bool wifiUp = false, timeSynced = false, setupActive = false;
  struct Wx { bool valid = false, day = true; int code = 0; float tempF = 0; } wx[cfg::CITIES];
  char msg[cfg::MESSAGE_MAX + 1] = ""; int msgId = 0;      // the latest message from the paired chat
  int extraPhotos = 0, photoSeq = 0;                       // photos sent to the bot, kept in the board's file storage
  bool polledOnce = false;                                 // at least one successful check for messages since start
};

class Net {
 public:
  void begin() {
    lock_ = xSemaphoreCreateMutex();
    prefs_.begin("snow", false);
    for (int i = 0; i < SLOTS; i++) { ssid_[i] = prefs_.getString(key("ssid", i), ""); pass_[i] = prefs_.getString(key("pass", i), ""); }
    token_ = prefs_.getString("token", ""); owner_ = prefs_.getLong64("owner", 0); offset_ = prefs_.getLong64("tgoff", 0);
    String m = prefs_.getString("msg", ""); strlcpy(st_.msg, m.c_str(), sizeof(st_.msg)); st_.msgId = prefs_.getInt("msgid", 0);
    heartPending_ = prefs_.getBool("heart", false);
    fsOk_ = LittleFS.begin(true, "/littlefs", 10, "spiffs");       // formats the storage area the first time
    if (fsOk_) LittleFS.mkdir("/p");
    st_.extraPhotos = fsOk_ ? prefs_.getInt("nphoto", 0) : 0;
    refreshFlags();
    st_.timeSynced = time(nullptr) > 1700000000;           // the clock keeps running through deep sleep
    xTaskCreatePinnedToCore([](void* self) { ((Net*)self)->run(); }, "net", 16384, this, 1, &task_, 0);
  }

  NetState snapshot() { NetState s; xSemaphoreTake(lock_, portMAX_DELAY); s = st_; xSemaphoreGive(lock_); return s; }
  void requestSetup() { wantSetup_ = true; }
  void cancelSetup() { cancelSetup_ = true; }
  void setStatus(int battPct, bool charging) { battPct_ = battPct; charging_ = charging; }   // for the bot's /status answer
  static void photoPath(int i, char* out, size_t cap) { snprintf(out, cap, "/p/%d.jpg", i); }
  void sendHeart() { heartPending_ = true; prefs_.putBool("heart", true); }   // remembered, so it still goes out if WiFi is away right now
  bool busy() const { return working_; }                  // in the middle of talking to the internet
  // Switch the radio off for good (before deep sleep). Waits briefly for anything in flight.
  void stop() {
    stop_ = true;
    for (int i = 0; i < 240 && !stopped_; i++) delay(50);   // lets a request that is under way finish (12 s at most)
    WiFi.disconnect(true); WiFi.mode(WIFI_OFF);
  }

 private:
  static constexpr int SLOTS = 3;
  SemaphoreHandle_t lock_ = nullptr; TaskHandle_t task_ = nullptr;
  Preferences prefs_; WiFiMulti multi_;
  String ssid_[SLOTS], pass_[SLOTS], token_;
  int64_t owner_ = 0, offset_ = 0;
  NetState st_;
  volatile bool wantSetup_ = false, cancelSetup_ = false, heartPending_ = false, stop_ = false, stopped_ = false, working_ = false;
  uint32_t lastPoll_ = 0, lastWx_ = 0, lastTry_ = 0; bool wxEver_ = false, multiLoaded_ = false, fsOk_ = false;
  volatile int battPct_ = 0; volatile bool charging_ = false;

  static const char* key(const char* base, int i) { static char k[8]; snprintf(k, sizeof(k), "%s%d", base, i); return k; }
  template <typename F> void edit(F f) { xSemaphoreTake(lock_, portMAX_DELAY); f(st_); xSemaphoreGive(lock_); }
  void refreshFlags() { bool n = ssid_[0].length() > 0, b = token_.length() > 10, p = owner_ != 0; edit([&](NetState& s) { s.hasNetworks = n; s.hasBot = b; s.paired = p; }); }

  void run() {
    for (;;) {
      if (stop_) { stopped_ = true; vTaskDelay(portMAX_DELAY); }
      if (wantSetup_) { wantSetup_ = false; setupPortal(); }
      if (ssid_[0].length() == 0) { vTaskDelay(pdMS_TO_TICKS(300)); continue; }
      if (WiFi.status() != WL_CONNECTED) {
        edit([](NetState& s) { s.wifiUp = false; });
        if (millis() - lastTry_ > 15000 || lastTry_ == 0) { lastTry_ = millis(); connect(); }
        vTaskDelay(pdMS_TO_TICKS(250)); continue;
      }
      edit([](NetState& s) { s.wifiUp = true; });
      working_ = true;
      if (!snapshotSynced()) syncTime();
      if (heartPending_ && token_.length() > 10 && owner_) { heartPending_ = false; prefs_.putBool("heart", false); String t = String("\xE2\x9D\xA4\xEF\xB8\x8F ") + cfg::HEART_REPLY + " \"" + currentMsg() + "\""; say(t); }
      if (token_.length() > 10 && (millis() - lastPoll_ > cfg::CHECK_MAIL_EVERY_S * 1000UL || lastPoll_ == 0)) { lastPoll_ = millis(); pollMessages(); }
      if (!wxEver_ || millis() - lastWx_ > cfg::WEATHER_EVERY_MIN * 60000UL) { lastWx_ = millis(); if (fetchWeather()) wxEver_ = true; else lastWx_ = millis() - cfg::WEATHER_EVERY_MIN * 60000UL + 60000UL; }
      working_ = false;
      vTaskDelay(pdMS_TO_TICKS(200));
    }
  }
  bool snapshotSynced() { bool v; edit([&](NetState& s) { v = s.timeSynced; }); return v; }
  String currentMsg() { String m; edit([&](NetState& s) { m = s.msg; }); return m; }

  void connect() {
    WiFi.mode(WIFI_STA); WiFi.setSleep(true);              // the radio naps between packets: much less power
    if (!multiLoaded_) { for (int i = 0; i < SLOTS; i++) if (ssid_[i].length()) multi_.addAP(ssid_[i].c_str(), pass_[i].c_str()); multiLoaded_ = true; }
    multi_.run(8000);                                      // joins whichever remembered network is in range
  }

  void syncTime() {
    configTime(0, 0, "pool.ntp.org", "time.google.com");
    for (int i = 0; i < 25 && time(nullptr) < 1700000000 && !stop_; i++) vTaskDelay(pdMS_TO_TICKS(200));
    if (time(nullptr) > 1700000000) edit([](NetState& s) { s.timeSynced = true; });
  }

  // ---- the setup page ----
  void setupPortal() {
    edit([](NetState& s) { s.setupActive = true; s.wifiUp = false; });
    cancelSetup_ = false;
    {
      WiFiManager wm;
      WiFiManagerParameter bot("bot", "Telegram bot token (leave empty to keep the current one)", "", 64);
      wm.addParameter(&bot);
      bool saved = false;
      wm.setSaveConfigCallback([&]() { saved = true; });
      wm.setConfigPortalBlocking(false); wm.setBreakAfterConfig(true); wm.setDebugOutput(false);
      wm.setTitle("Snowflake"); wm.setConnectTimeout(20);
      wm.startConfigPortal("Snowflake");
      uint32_t t0 = millis();
      while (!saved && !cancelSetup_ && !stop_ && millis() - t0 < cfg::SETUP_TIMEOUT_S * 1000UL) { wm.process(); vTaskDelay(pdMS_TO_TICKS(10)); }
      if (saved) {
        String s = wm.getWiFiSSID(true), p = wm.getWiFiPass(true), t = bot.getValue(); t.trim();
        if (s.length()) rememberNetwork(s, p);
        if (t.length() > 10 && t != token_) { token_ = t; prefs_.putString("token", token_); owner_ = 0; offset_ = 0; prefs_.putLong64("owner", 0); prefs_.putLong64("tgoff", 0); }
      }
      wm.stopConfigPortal();
    }
    WiFi.softAPdisconnect(true); WiFi.mode(WIFI_STA);
    multiLoaded_ = false; multi_ = WiFiMulti(); lastTry_ = 0; lastPoll_ = 0;
    refreshFlags();
    edit([](NetState& s) { s.setupActive = false; });
  }
  void rememberNetwork(const String& s, const String& p) {       // newest first; a network already known just moves to the front
    int at = SLOTS - 1; for (int i = 0; i < SLOTS; i++) if (ssid_[i] == s) { at = i; break; }
    for (int i = at; i > 0; i--) { ssid_[i] = ssid_[i - 1]; pass_[i] = pass_[i - 1]; }
    ssid_[0] = s; pass_[0] = p;
    for (int i = 0; i < SLOTS; i++) { prefs_.putString(key("ssid", i), ssid_[i]); prefs_.putString(key("pass", i), pass_[i]); }
  }

  // ---- small web helpers ----
  bool httpsGet(const String& url, String& body, int timeoutMs = 8000) {
    WiFiClientSecure c; c.setInsecure();                    // encrypted, but the server's certificate is not checked
    HTTPClient h; h.setTimeout(timeoutMs); h.setConnectTimeout(timeoutMs);
    if (!h.begin(c, url)) return false;
    int code = h.GET(); bool ok = code == 200; if (ok) body = h.getString();
    h.end(); return ok;
  }
  static String urlEncode(const String& s) {
    String o; char b[4];
    for (size_t i = 0; i < s.length(); i++) { uint8_t ch = s[i]; if (isalnum(ch) || ch == '-' || ch == '_' || ch == '.') o += (char)ch; else { snprintf(b, sizeof(b), "%%%02X", ch); o += b; } }
    return o;
  }
  String api(const char* method) { return String("https://api.telegram.org/bot") + token_ + "/" + method; }
  void say(const String& text) { String r; httpsGet(api("sendMessage") + "?chat_id=" + String((long long)owner_) + "&text=" + urlEncode(text), r); }

  // The screen's lettering only has plain keyboard characters, so anything else is swapped or dropped.
  static void plainText(const char* in, char* out, size_t cap) {
    size_t n = 0; const uint8_t* p = (const uint8_t*)in;
    auto put = [&](const char* s) { while (*s && n + 1 < cap) out[n++] = *s++; };
    while (*p && n + 1 < cap) {
      if (*p == '\n' || *p == '\t') { put(" "); p++; }
      else if (*p >= 32 && *p < 127) { out[n++] = *p++; }
      else if (p[0] == 0xE2 && p[1] == 0x9D && p[2] == 0xA4) { put("<3"); p += 3; }                       // red heart
      else if (p[0] == 0xE2 && p[1] == 0x80 && (p[2] == 0x98 || p[2] == 0x99)) { put("'"); p += 3; }      // curly apostrophes
      else if (p[0] == 0xE2 && p[1] == 0x80 && (p[2] == 0x9C || p[2] == 0x9D)) { put("\""); p += 3; }     // curly quotes
      else if (p[0] == 0xE2 && p[1] == 0x80 && (p[2] == 0x93 || p[2] == 0x94)) { put("-"); p += 3; }      // long dashes
      else if (p[0] == 0xE2 && p[1] == 0x80 && p[2] == 0xA6) { put("..."); p += 3; }
      else { p++; while ((*p & 0xC0) == 0x80) p++; }                                                       // any other symbol or emoji
    }
    while (n > 0 && out[n - 1] == ' ') n--;
    out[n] = 0;
  }

  // ---- photos sent to the bot ----
  int photoCount() { int v; edit([&](NetState& s) { v = s.extraPhotos; }); return v; }
  void setPhotoCount(int v, bool added) { prefs_.putInt("nphoto", v); edit([&](NetState& s) { s.extraPhotos = v; if (added) s.photoSeq++; }); }
  // Downloads one of the sizes Telegram offers for a photo and keeps it if the screen can show it.
  bool downloadPhoto(const char* fileId, int slot) {
    String body;
    if (!httpsGet(api("getFile") + "?file_id=" + fileId, body)) return false;
    JsonDocument doc;
    if (deserializeJson(doc, body) || !doc["ok"].as<bool>()) return false;
    const char* path = doc["result"]["file_path"] | ""; long size = doc["result"]["file_size"] | 0L;
    if (!path[0] || size <= 0 || size > cfg::PHOTO_MAX_BYTES) return false;
    uint8_t* buf = (uint8_t*)ps_malloc(size);
    if (!buf) return false;
    bool ok = false;
    {
      WiFiClientSecure c; c.setInsecure(); HTTPClient h; h.setTimeout(10000);
      if (h.begin(c, String("https://api.telegram.org/file/bot") + token_ + "/" + path) && h.GET() == 200) {
        WiFiClient* s = h.getStreamPtr(); long got = 0; uint32_t t0 = millis();
        while (got < size && millis() - t0 < 20000) { int r = s->read(buf + got, size - got); if (r > 0) { got += r; t0 = millis(); } else vTaskDelay(pdMS_TO_TICKS(5)); }
        ok = got == size;
      }
      h.end();
    }
    int w = 0, hh = 0; bool prog = false;
    if (ok) ok = jpegInfo(buf, size, w, hh, prog) && !prog;      // the kind of JPEG that "sharpens as it loads" cannot be shown
    if (ok) {
      char p[24]; photoPath(slot, p, sizeof(p));
      File f = LittleFS.open(p, "w"); ok = f && f.write(buf, size) == (size_t)size; if (f) f.close();
      if (!ok) LittleFS.remove(p);
    }
    free(buf);
    return ok;
  }
  void handlePhoto(JsonArray sizes) {
    if (!fsOk_) { say("I could not open my photo storage, so I can't keep new photos."); return; }
    int have = photoCount();
    if (have >= cfg::EXTRA_PHOTOS_MAX || LittleFS.totalBytes() - LittleFS.usedBytes() < (size_t)cfg::PHOTO_MAX_BYTES * 2) { say("My photo storage is full. Send /removelast or /clearphotos to make room."); return; }
    // Telegram sends the same photo in several sizes, smallest first. Try the smallest one that still covers the screen,
    // then the others, until one is in a format the screen can show.
    int count = sizes.size(), order[8], m = 0, first = count - 1;
    for (int i = 0; i < count && i < 8; i++) { int w = sizes[i]["width"] | 0, h = sizes[i]["height"] | 0; if ((w < h ? w : h) >= 240) { first = i; break; } }
    order[m++] = first; for (int i = first + 1; i < count && m < 8; i++) order[m++] = i; for (int i = first - 1; i >= 0 && m < 8; i--) order[m++] = i;
    for (int k = 0; k < m && !stop_; k++) {
      const char* id = sizes[order[k]]["file_id"] | "";
      if (id[0] && downloadPhoto(id, have)) { setPhotoCount(have + 1, true); say(String("Photo added. It shows next, then joins the shuffle (") + (have + 1) + " added so far)."); return; }
    }
    say("I couldn't use that photo. Try sending a screenshot of it instead.");
  }
  void handleCommand(const char* text) {
    String t = text; t.toLowerCase(); int sp = t.indexOf(' '); if (sp > 0) t = t.substring(0, sp); int at = t.indexOf('@'); if (at > 0) t = t.substring(0, at);
    if (t == "/removelast") {
      int have = photoCount();
      if (have > 0) { char p[24]; photoPath(have - 1, p, sizeof(p)); LittleFS.remove(p); setPhotoCount(have - 1, false); say(String("Removed the last photo you sent. ") + (have - 1) + " added photos left."); }
      else say("There are no added photos to remove. (The ones built in stay.)");
    } else if (t == "/clearphotos") {
      int have = photoCount(); char p[24];
      for (int i = 0; i < have; i++) { photoPath(i, p, sizeof(p)); LittleFS.remove(p); }
      setPhotoCount(0, false); say("Removed all the photos you sent. The ones built in stay.");
    } else if (t == "/clearmessage") {
      prefs_.putString("msg", ""); edit([](NetState& s) { s.msg[0] = 0; }); say("Cleared the message on the snowflake.");
    } else if (t == "/status") {
      String m; edit([&](NetState& s) { m = s.msg; });
      say(String("Awake and on WiFi (") + WiFi.SSID() + "). Battery " + battPct_ + "%" + (charging_ ? ", charging" : "") + ". " + photoCount() + " added photos. Message showing: " + (m.length() ? "\"" + m + "\"" : String("none")) + ".");
    } else if (t == "/start" || t == "/help") {
      say("Send text: it replaces the message on the snowflake.\nSend a photo: it is added to the photos.\n/status  /removelast  /clearphotos  /clearmessage\nWhile it sleeps it checks in about every " + String(cfg::CHECK_MAIL_ASLEEP_MIN) + " minutes.");
    } else say("I don't know that one. Send /help.");
  }
  void registerCommands() {                                 // makes the commands show up as a menu in the Telegram chat
    String r, json = "[{\"command\":\"status\",\"description\":\"How the snowflake is doing\"},{\"command\":\"removelast\",\"description\":\"Remove the last photo you sent\"},"
                     "{\"command\":\"clearphotos\",\"description\":\"Remove all photos you sent\"},{\"command\":\"clearmessage\",\"description\":\"Clear the message\"},{\"command\":\"help\",\"description\":\"What I can do\"}]";
    httpsGet(api("setMyCommands") + "?commands=" + urlEncode(json), r);
  }

  // ---- messages ----
  void pollMessages() {
    String body;
    if (!httpsGet(api("getUpdates") + "?timeout=0&limit=5&allowed_updates=%5B%22message%22%5D&offset=" + String((long long)offset_), body)) return;
    JsonDocument doc;
    if (deserializeJson(doc, body) || !doc["ok"].as<bool>()) return;
    char latest[cfg::MESSAGE_MAX + 1] = ""; bool got = false, pairedNow = false; int64_t newOffset = offset_; int id = 0;
    for (JsonObject u : doc["result"].as<JsonArray>()) {
      int64_t uid = u["update_id"].as<int64_t>(); if (uid + 1 > newOffset) newOffset = uid + 1;
      int64_t chat = u["message"]["chat"]["id"].as<int64_t>(); const char* text = u["message"]["text"] | "";
      if (!chat) continue;
      if (!owner_) { owner_ = chat; prefs_.putLong64("owner", owner_); pairedNow = true; }    // the first person to write to the bot owns it
      if (chat != owner_) continue;                                                           // strangers are ignored
      if (pairedNow && text[0] == '/') continue;                                              // the very first /start only pairs
      if (!u["message"]["photo"].isNull()) { handlePhoto(u["message"]["photo"].as<JsonArray>()); continue; }
      if (text[0] == '/') { handleCommand(text); continue; }
      if (!text[0]) { say("I can show text and photos. Other things (stickers, voice, video) I have to skip."); continue; }
      char clean[cfg::MESSAGE_MAX + 1]; plainText(text, clean, sizeof(clean));
      if (clean[0]) { strlcpy(latest, clean, sizeof(latest)); got = true; id = (int)(uid & 0x7FFFFFFF); }
    }
    if (newOffset != offset_) { offset_ = newOffset; prefs_.putLong64("tgoff", offset_); }
    if (pairedNow) { refreshFlags(); registerCommands(); say("Paired with the snowflake. Send text to change its message, or a photo to add to its photos. /help lists the rest."); }
    if (got) {
      prefs_.putString("msg", latest); prefs_.putInt("msgid", id);
      edit([&](NetState& s) { strlcpy(s.msg, latest, sizeof(s.msg)); s.msgId = id; });
      say("Delivered to the snowflake.");
    }
    edit([](NetState& s) { s.polledOnce = true; });
  }

  // ---- weather ----
  bool fetchWeather() {                                   // one request covers every city
    String lat, lon, body;
    for (int i = 0; i < cfg::CITIES; i++) { if (i) { lat += ","; lon += ","; } lat += String(cfg::CITY_LAT[i], 4); lon += String(cfg::CITY_LON[i], 4); }
    if (!httpsGet("https://api.open-meteo.com/v1/forecast?latitude=" + lat + "&longitude=" + lon + "&current=temperature_2m,weather_code,is_day&temperature_unit=fahrenheit", body)) return false;
    JsonDocument doc;
    if (deserializeJson(doc, body)) return false;
    bool any = false;
    for (int i = 0; i < cfg::CITIES; i++) {
      JsonVariant cur;                                    // a list for several cities, a single object for one
      if (doc.is<JsonArray>()) cur = doc[i]["current"]; else cur = doc["current"];
      if (cur.isNull()) continue;
      float t = cur["temperature_2m"] | 0.0f; int code = cur["weather_code"] | 0; bool day = (cur["is_day"] | 1) == 1;
      edit([&](NetState& s) { s.wx[i].valid = true; s.wx[i].tempF = t; s.wx[i].code = code; s.wx[i].day = day; });
      any = true;
    }
    return any;
  }
};
