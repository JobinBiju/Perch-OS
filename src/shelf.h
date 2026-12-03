#pragma once
// The cloud shelf: books the portal uploaded to the sync Worker (github.com/JobinBiju/Perch-Cloud, whose README is the
// contract), which this Perch downloads when it is online. A check runs when Wi-Fi comes up, when the library is
// opened, and every 15 minutes: GET /v1/shelf lists the files and the removals, each with a `t` that changes with every
// upload. The `t` applied for each name is kept, so a file is fetched once and a book deleted here stays deleted.
// A background task does the network part and writes a download to <name>.part; the main loop then moves it into
// place (shelfLoop), as the portal's own upload does, so the library and an open book never see half a file.
// This board uses book.txt and book.cov; the e-paper Perch's .cvl and .img are skipped.
#include "portal.h"

struct ShelfState {
  volatile bool want = false, busy = false, ready = false, reportWant = false, reportReady = false;
  String name, body, err; uint32_t t = 0; bool del = false, changed = false;   // one file waiting for the main loop
  String rename; volatile bool renameReady = false;   // a new name for this Perch, from the report's answer, for the main loop to take
  uint32_t lastCheck = 0; bool wasOnline = false;
} sh;
Preferences shPrefs;   // its own handle: the task must not share the main loop's
static const uint32_t SHELF_EVERY_MS = 15 * 60000UL, SHELF_REPORT_S = 14 * 60UL;   // a report with every check, so the portal can tell an awake Perch from one that is off

void shelfCheck() { if (syncOn()) sh.want = true; }
static String shelfKey(const String &f) { uint32_t h = 2166136261u; for (char c : f) { h ^= (uint8_t)c; h *= 16777619u; } char k[12]; snprintf(k, sizeof k, "s%08lx", (unsigned long)h); return k; }
static uint32_t shelfApplied(const String &f) { shPrefs.begin("shelf", true); uint32_t t = shPrefs.getUInt(shelfKey(f).c_str(), 0); shPrefs.end(); return t; }
static void shelfApply(const String &f, uint32_t t) { shPrefs.begin("shelf", false); shPrefs.putUInt(shelfKey(f).c_str(), t); shPrefs.end(); }
static bool shelfName(const String &n) {   // book.txt or a sidecar, with a plain name
  if (!(n.endsWith(".txt") || n.endsWith(".cov") || n.endsWith(".cvl") || n.endsWith(".img")) || n.length() < 5 || n.length() > 48 || n[0] == '.') return false;
  for (char c : n) if (!(isalnum((uint8_t)c) || c == '-' || c == '_' || c == '.')) return false;
  return n.indexOf("..") < 0;
}
static bool shelfBegin(HTTPClient &h, WiFiClientSecure &c, const String &path) {
  c.setInsecure(); c.setHandshakeTimeout(10); h.setTimeout(15000); h.setConnectTimeout(8000);
  if (!h.begin(c, cfg.syncUrl + path)) return false;
  h.useHTTP10(true);   // the answer then runs to the end of the connection, with no chunk lengths in it, so shelfBody can read it plainly
  h.addHeader("Authorization", "Bearer " + cfg.syncKey); return true;
}
// The answer's body, read a piece at a time and pausing while nothing has come. HTTPClient's own getString waits on a
// slow connection without ever pausing, and after five seconds of that the task watchdog restarts the board.
static String shelfBody(HTTPClient &h, size_t cap) {
  String out; auto *st = h.getStreamPtr(); int len = h.getSize(); uint32_t idle = millis(); uint8_t buf[512];
  if (len > 0) out.reserve(len < (int)cap ? len : cap);
  while (st && out.length() < cap && millis() - idle < 12000 && (len < 0 || (int)out.length() < len)) {
    int n = st->available();
    if (n > 0) { n = st->read(buf, n > (int)sizeof buf ? sizeof buf : n); if (n > 0) { out.concat((const char *)buf, n); idle = millis(); } delay(1); }
    else if (!st->connected()) break;
    else delay(10);
  }
  return out;
}
// hand one file to the main loop and wait until it has been dealt with
static void shelfHand(const String &name, uint32_t t, bool del) {
  sh.name = name; sh.t = t; sh.del = del; sh.ready = true;
  while (sh.ready) delay(20);
}
// The file a download is written to. A megabyte arriving over a fast link kept this task running for longer than the
// 5 s task watchdog allows core 0's idle task to go unserved, and the board restarted; a tick's rest per block lets it run.
struct ShelfOut : public Stream {
  File &f; explicit ShelfOut(File &file) : f(file) {}
  size_t write(uint8_t b) override { return f.write(b); }
  size_t write(const uint8_t *b, size_t n) override { size_t w = f.write(b, n); vTaskDelay(1); return w; }
  int available() override { return 0; } int read() override { return -1; } int peek() override { return -1; } void flush() override { f.flush(); }
};
void shelfTask(void *) {
  for (;;) {
    if (!sh.want || !syncOn() || !netConnected() || !bookFS) { delay(100); continue; }
    sh.want = false; sh.busy = true; sh.lastCheck = millis(); sh.err = "";
    String list; int code;
    xSemaphoreTake(netMutex, portMAX_DELAY);
    { WiFiClientSecure c; HTTPClient h; code = shelfBegin(h, c, "/v1/shelf") ? h.GET() : -1; if (code == 200) list = shelfBody(h, 256 * 1024); h.end(); }
    Serial.printf("shelf: list -> %d, %u bytes\n", code, (unsigned)list.length());
    xSemaphoreGive(netMutex);
    JsonDocument d; int got = 0, gone = 0;
    if (code != 200 || deserializeJson(d, list)) { sh.err = "shelf " + String(code); Serial.printf("shelf: list -> %d\n", code); sh.busy = false; continue; }
    list = String();
    for (int pass = 0; pass < 2; pass++) for (JsonObject it : d["items"].as<JsonArray>()) {   // covers first and the text last, so a book appears whole
      String f = (const char *)(it["f"] | ""); uint32_t t = it["t"] | 0; bool del = (it["del"] | 0) != 0; uint32_t size = it["size"] | 0;
      if (!shelfName(f) || !t || f.endsWith(".txt") != (pass == 1) || shelfApplied(f) == t) continue;
      if (f.endsWith(".cvl") || f.endsWith(".img")) { shelfApply(f, t); continue; }   // the e-paper Perch's files
      if (del) { shelfHand(f, t, true); gone++; continue; }
      if (!netConnected()) break;
      if (storageTotal() - storageUsed() < (uint64_t)size + 65536) { sh.err = "no room for " + f; Serial.printf("shelf: no room for %s\n", f.c_str()); continue; }
      String part = String(BOOK_DIR) + "/" + f + ".part"; int n = -1; uint32_t t0 = millis();
      xSemaphoreTake(netMutex, portMAX_DELAY);
      { WiFiClientSecure c; HTTPClient h; code = shelfBegin(h, c, "/v1/shelf/" + f) ? h.GET() : -1;
        if (code == 200) { File o = bookFS->open(part, FILE_WRITE); if (o) { ShelfOut out(o); n = h.writeToStream(&out); o.close(); } }
        h.end(); }
      xSemaphoreGive(netMutex);
      Serial.printf("shelf: %s -> %d, %d of %lu bytes in %lu ms\n", f.c_str(), code, n, (unsigned long)size, (unsigned long)(millis() - t0));
      if (code != 200 || n != (int)size) { bookFS->remove(part); sh.err = "fetch " + f + " " + String(code); continue; }
      shelfHand(f, t, false); got++;
    }
    if (got || gone) Serial.printf("shelf: %d file(s) in, %d out\n", got, gone);
    // tell the portal what this Perch holds: when that changed, and now and then for the battery
    sh.reportReady = false; sh.reportWant = true; while (sh.reportWant) delay(20);
    uint32_t hsh = 5381; int b0 = sh.body.indexOf("\"bat\""); for (int i = 0; i < (int)sh.body.length(); i++) if (b0 < 0 || i < b0 || i > b0 + 9) hsh = hsh * 33 + (uint8_t)sh.body[i];
    shPrefs.begin("shelf", true); uint32_t lastH = shPrefs.getUInt("rh", 0), lastT = shPrefs.getUInt("rt", 0); shPrefs.end();
    uint32_t now = clockValid() ? (uint32_t)time(nullptr) : 0;
    if (netConnected() && (hsh != lastH || !now || now - lastT > SHELF_REPORT_S)) {
      xSemaphoreTake(netMutex, portMAX_DELAY);
      { WiFiClientSecure c; HTTPClient h; code = -1; if (shelfBegin(h, c, "/v1/dev/" + portalId())) { h.addHeader("Content-Type", "application/json"); code = h.sendRequest("PUT", (uint8_t *)sh.body.c_str(), sh.body.length()); }
        // A name given in the phone app comes back with the answer until a report carries it: 1 to 32 bytes, no control characters.
        if (code == 200 && !sh.renameReady) {
          String ans = shelfBody(h, 1024); int at = ans.indexOf('{');
          JsonDocument d; if (at >= 0 && !deserializeJson(d, ans.substring(at))) { String n = (const char *)(d["rename"] | ""); bool ok = n.length() >= 1 && n.length() <= 32 && n != cfg.name; for (char c : n) if ((uint8_t)c < 32 || c == 127) ok = false; if (ok) { sh.rename = n; sh.renameReady = true; } }
        }
        h.end(); }
      xSemaphoreGive(netMutex);
      Serial.printf("shelf: report -> %d\n", code);
      if (code == 200) { shPrefs.begin("shelf", false); shPrefs.putUInt("rh", hsh); shPrefs.putUInt("rt", now); shPrefs.end(); }
    }
    sh.busy = false;
  }
}
void shelfBegin() { xTaskCreatePinnedToCore(shelfTask, "shelf", 12288, nullptr, 1, nullptr, 0); }
// the main loop's part: move a finished download into place or remove a book, and build the report
void shelfLoop() {
  if (sh.renameReady) {   // kept with the settings, then reported at once so the service stops offering it
    cfg.name = sh.rename; cfgSave(); Serial.println("shelf: this Perch has a new name"); sh.renameReady = false; shelfCheck();
  }
  bool online = netConnected();
  if (online && (!sh.wasOnline || millis() - sh.lastCheck > SHELF_EVERY_MS) && !sh.busy && !sh.want) { shelfCheck(); sh.lastCheck = millis(); }
  sh.wasOnline = online;
  if (sh.ready && bookFS) {
    String fin = String(BOOK_DIR) + "/" + sh.name, part = fin + ".part"; bool mine = book.file == sh.name && book.buf;
    if (sh.del && book.buf && book.file.length() && sh.name.startsWith(book.file.substring(0, book.file.length() - 4) + ".")) { sh.ready = false; return; }   // not from under the reader: left for a later check
    if (sh.del) {   // the files only: the reading place and the notes stay, should the book come back
      bookFS->remove(fin);
      if (sh.name.endsWith(".txt")) for (const char *e : {".cov", ".cvl"}) bookFS->remove(String(BOOK_DIR) + "/" + sh.name.substring(0, sh.name.length() - 4) + e);
      Serial.printf("shelf: removed %s\n", sh.name.c_str());
    } else {
      if (mine) bookSave();   // replacing the open book: keep its position
      bookFS->remove(fin);
      if (!bookFS->rename(part, fin)) { bookFS->remove(part); Serial.printf("shelf: could not save %s\n", sh.name.c_str()); sh.ready = false; return; }   // not applied: tried again at the next check
      if (mine) bookLoad(sh.name);
    }
    shelfApply(sh.name, sh.t); libScan(); if (current() == &libraryScreen) libraryScreen.dirty = true;
    sh.ready = false;
  }
  if (sh.reportWant) {
    String j = "{\"name\":" + jsonStr(cfg.name) + ",\"kind\":\"2.8\\u2033 LCD\",\"type\":\"lcd\",\"fw\":\"" PERCH_VERSION "\",\"free\":" + String((double)(storageTotal() - storageUsed()), 0) + ",\"books\":[";
    bool first = true; for (int i = 0; i < nlib; i++) { if (!lib[i].file.length()) continue; if (!first) j += ","; first = false; j += "{\"f\":" + jsonStr(lib[i].file) + ",\"pct\":" + String(lib[i].pct) + "}"; }
    j += "],\"charging\":" + String(bat.charging ? 1 : 0); if (bat.present) j += ",\"bat\":" + String(bat.pct);
    sh.body = j + "}"; sh.reportWant = false;
  }
}
