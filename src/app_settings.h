#pragma once
// Settings: Wi-Fi (scan, pick, type password), location, brightness, units, theme, rotation, storage, about.
// Layout: 296 px cards inside 12 px margins; list rows 36 tall on a 40 px pitch from y 52.
#include "ui.h"
#include "net.h"
#include "keyboard.h"
#include "storage.h"

// ---------- Wi-Fi password entry ----------
struct WifiPasswordScreen : Screen {
  String ssid, pass;
  const char *name() override { return "Password"; }
  void begin(const String &s) { ssid = s; pass = ""; }
  void enter() override {
    kb.open(&pass, true, [this]() {
      netRemember(ssid, pass); kb.close(); netConnectTo(ssid, pass); popScreen();
    }, [this]() { dirty = true; });
  }
  void leave() override { kb.close(); }
  void render() override {
    frame.fillScreen(C.BG); drawStatusBar(); drawTitle("Join Network");
    textf(MARGIN, 59, C.DIM, F12, textdatum_t::middle_left, "Password for \"%s\"", ssid.c_str());
    drawField(MARGIN, 70, ROW_W, 36, pass, true, "Password", 36); icon(MARGIN + 20, 88, IC_LOCK, IC16, C.DIM);
    kb.draw();
  }
  void tick() override { static uint32_t last = 0; if (kb.tick()) dirty = true; if (millis() - last > 500) { last = millis(); dirty = true; } }
  void onTap(int x, int y) override { if (kb.tap(x, y)) dirty = true; }
} wifiPasswordScreen;

// ---------- Wi-Fi list ----------
struct WifiScreen : Screen {
  int scroll = 0, n = 0, pull = 0; uint32_t lastStatus = 0, seenSeq = 0; int pressed = -1; bool failed = false;
  static constexpr int LIST_Y = 122;   // status card 52..96, "Networks" label, rows from 122
  const char *name() override { return "Wi-Fi"; }
  bool scanning() { return netState == NS_SCANNING; }
  void startScan() { failed = !netStartScan(); dirty = true; }
  void enter() override { n = 0; startScan(); }
  void leave() override { if (!netConnected()) netNextTry = 0; }
  String current() { return netConnected() ? WiFi.SSID() : cfg.ssid; }
  bool canForget() { return current().length() && netFind(current()) >= 0; }
  void render() override {
    frame.fillScreen(C.BG); drawStatusBar(); drawTitle("Wi-Fi");
    // status card: wifi glyph, state + ssid · ip, Forget chip
    card(MARGIN, CONTENT_Y, ROW_W, 44, C.CARD, 10);
    bool on = netConnected(); uint16_t col = on ? C.GREEN : nnets ? C.ORANGE : C.DIM;
    icon(33, 74, IC_WIFI, IC18, col);
    int right = W - MARGIN - 12;
    if (canForget()) { frame.setFont(F12M); int fw = frame.textWidth("Forget") + 20; frame.fillSmoothRoundRect(right - fw, CONTENT_Y + 10, fw, 24, 12, C.CARD2); text(right - fw / 2, CONTENT_Y + 22, "Forget", C.RED, F12M, textdatum_t::middle_center); right -= fw + 8; }
    text(52, CONTENT_Y + 14, on ? "Connected" : netStatusText(), col, F12M, textdatum_t::middle_left);
    String sub = on ? (portrait() ? WiFi.SSID() : WiFi.SSID() + " \xC2\xB7 " + WiFi.localIP().toString()) : nnets ? String(nnets) + " saved" : String("Pick a network to join");
    frame.setFont(F12); while (sub.length() > 1 && frame.textWidth(sub) > right - 52) sub.remove(sub.length() - 1);
    text(52, CONTENT_Y + 30, sub.c_str(), C.DIM, F12, textdatum_t::middle_left);
    text(MARGIN, 111, "Networks", C.DIM, F12M, textdatum_t::middle_left);
    // list
    frame.setClipRect(0, LIST_Y, W, H - LIST_Y);
    if (n == 0) text(W / 2, LIST_Y + 36, scanning() ? "Scanning..." : failed ? "Scan failed. Tap to retry" : portrait() ? "None found. Tap to retry" : "No networks found. Tap to retry", C.DIM, F16, textdatum_t::middle_center);
    for (int i = 0; i < n; i++) {
      int y = LIST_Y + i * ROW_PITCH - scroll + pull; if (y > H || y + ROW_H < LIST_Y) continue;
      card(MARGIN, y, ROW_W, ROW_H, pressed == i ? C.CARD2 : C.CARD, 10); int cy = y + ROW_H / 2;
      String ss = WiFi.SSID(i); if (!ss.length()) ss = "(hidden)";
      bool cur = netConnected() && ss == WiFi.SSID(); bool known = netFind(ss) >= 0;
      int r = WiFi.RSSI(i); bool locked = WiFi.encryptionType(i) != WIFI_AUTH_OPEN;
      // right to left: chevron, lock, signal, "saved"
      chevron(CHEV_X, cy, C.DIM); int rx = CHEV_X - 8 - 10;
      if (locked) { glyphLock(rx - 6, cy, C.DIM); rx -= 12 + 10; }
      icon(rx - 8, cy, IC_WIFI, IC16, r > -75 ? C.TEXT : C.DIM); rx -= 16 + 10;
      if (known && !cur) { text(rx, cy, "saved", C.DIM, F12, textdatum_t::middle_right); frame.setFont(F12); rx -= frame.textWidth("saved") + 10; }
      frame.setFont(F16); while (ss.length() > 1 && frame.textWidth(ss) > rx - 24) ss.remove(ss.length() - 1);
      text(24, cy, ss.c_str(), cur ? C.ACCENT : C.TEXT, F16, textdatum_t::middle_left);
    }
    frame.clearClipRect();
    if (n) { frame.fillRect(0, H - 24, W, 24, C.BG); text(W / 2, H - 17, portrait() ? "Tap to join \xC2\xB7 pull to rescan" : "Tap a network to join \xC2\xB7 pull to rescan", C.DIM, F12, textdatum_t::middle_center); }
  }
  void tick() override {
    if (seenSeq != scanSeq) { seenSeq = scanSeq; n = scanCount; failed = (n == 0 && !scanning()); scroll = 0; dirty = true; }
    if (millis() - lastStatus > 1000) { lastStatus = millis(); dirty = true; }
  }
  void onMove(int x, int y, int dx, int dy) override {
    int maxScroll = max(0, n * ROW_PITCH - (H - 24 - LIST_Y)); pressed = -1;
    if (scroll == 0 && dy > 0 && y >= LIST_Y) pull = min(pull + dy / 2, 40); else scroll = constrain(scroll - dy, 0, maxScroll);
    dirty = true;
  }
  void onUp(int x, int y) override { if (pull >= 24 && !scanning()) startScan(); if (pull) { pull = 0; dirty = true; } }
  void onTap(int x, int y) override {
    if (y < LIST_Y) {
      if (x > W - 100 && y >= CONTENT_Y && y < CONTENT_Y + 44 && canForget()) {
        netForget(current()); cfg.ssid = ""; cfg.pass = ""; cfgSave(); WiFi.disconnect(); netState = NS_IDLE; netNextTry = millis() + 2000; dirty = true;
      }
      return;
    }
    if (n == 0) { if (!scanning()) startScan(); return; }   // tap the empty list to rescan
    int i = (y - LIST_Y + scroll) / ROW_PITCH; if (i < 0 || i >= n) return;
    String ss = WiFi.SSID(i); if (!ss.length()) return;
    int k = netFind(ss);
    if (k >= 0) { netConnectTo(nets[k].ssid, nets[k].pass); dirty = true; return; }                 // saved: join directly
    if (WiFi.encryptionType(i) == WIFI_AUTH_OPEN) { netRemember(ss, ""); netConnectTo(ss, ""); dirty = true; return; }
    wifiPasswordScreen.begin(ss); pushScreen(&wifiPasswordScreen);
  }
} wifiScreen;

// ---------- About: two grouped cards of key / value rows ----------
struct AboutScreen : Screen {
  uint32_t last = 0;
  const char *name() override { return "About"; }
  // card of `n` rows, 20 px each with hairlines, 6 px top/bottom padding; returns the y below it
  int group(int y, int n, std::function<void(int, int)> row) {
    card(MARGIN, y, ROW_W, 12 + n * 20, C.CARD, 12);
    for (int i = 0; i < n; i++) { int ry = y + 6 + i * 20; row(i, ry + 10); if (i + 1 < n) frame.drawFastHLine(MARGIN + 12, ry + 19, ROW_W - 24, C.CARD2); }
    return y + 12 + n * 20;
  }
  void kv(int cy, const char *k, String v) {
    text(MARGIN + 12, cy, k, C.DIM, F12, textdatum_t::middle_left);
    frame.setFont(F12); int kw = frame.textWidth(k); frame.setFont(F12M); while (v.length() > 1 && frame.textWidth(v) > ROW_W - 24 - kw - 8) v.remove(v.length() - 1);
    text(W - MARGIN - 12, cy, v.c_str(), C.TEXT, F12M, textdatum_t::middle_right);
  }
  void render() override {
    frame.fillScreen(C.BG); drawStatusBar(); drawTitle("About");
    if (portrait()) {   // the height gives IP, heap and PSRAM their own rows
      int y = group(CONTENT_Y, 6, [&](int i, int cy) {
        switch (i) {
          case 0: kv(cy, "Board", "ES3C28P \xC2\xB7 ESP32-S3"); break;
          case 1: kv(cy, "Wi-Fi", netConnected() ? WiFi.SSID() : String(netStatusText())); break;
          case 2: kv(cy, "IP", netConnected() ? WiFi.localIP().toString() : String("-")); break;
          case 3: kv(cy, "Signal", netConnected() ? String(WiFi.RSSI()) + " dBm" : "-"); break;
          case 4: kv(cy, "Portal", netConnected() ? "perch.local" : "-"); break;
          case 5: kv(cy, "Location", wx.ok ? wx.city : "-"); break;
        }
      });
      group(y + 8, 4, [&](int i, int cy) {
        switch (i) {
          case 0: kv(cy, "Battery", String(bat.mv / 1000.0f, 2) + " V \xC2\xB7 " + String(bat.pct) + "%" + (bat.usb ? " \xC2\xB7 USB" : "")); break;
          case 1: kv(cy, "Heap", String(ESP.getFreeHeap() / 1024) + " KB free"); break;
          case 2: kv(cy, "PSRAM", String(ESP.getFreePsram() / 1024) + " KB free"); break;
          case 3: kv(cy, "Books", storageText()); break;
        }
      });
      return;
    }
    int y = group(CONTENT_Y, 5, [&](int i, int cy) {
      switch (i) {
        case 0: kv(cy, "Board", "LCDWiki ES3C28P \xC2\xB7 ESP32-S3"); break;
        case 1: kv(cy, "Wi-Fi", netConnected() ? WiFi.SSID() + " \xC2\xB7 " + WiFi.localIP().toString() : String(netStatusText())); break;
        case 2: kv(cy, "Signal", netConnected() ? String(WiFi.RSSI()) + " dBm" : "-"); break;
        case 3: kv(cy, "Portal", netConnected() ? "http://perch.local" : "-"); break;
        case 4: kv(cy, "Location", wx.ok ? wx.city : "-"); break;
      }
    });
    group(y + 4, 3, [&](int i, int cy) {
      switch (i) {
        case 0: kv(cy, "Battery", String(bat.mv / 1000.0f, 2) + " V \xC2\xB7 " + String(bat.pct) + "%" + (bat.usb ? " \xC2\xB7 on USB" : "")); break;
        case 1: kv(cy, "Memory", "heap " + String(ESP.getFreeHeap() / 1024) + " KB \xC2\xB7 PSRAM " + String(ESP.getFreePsram() / 1024) + " KB"); break;
        case 2: kv(cy, "Books", storageText()); break;
      }
    });
  }
  void tick() override { if (millis() - last > 2000) { last = millis(); dirty = true; } }
} aboutScreen;

// ---------- Location: the cities found for the name typed; a tap makes one the place ----------
struct CityPickScreen : Screen {
  int scroll = 0, pressed = -1, seen = 0;
  const char *name() override { return "Cities"; }
  void enter() override { scroll = 0; pressed = -1; seen = cityFind.state; }
  int count() { return cityFind.state == 2 ? cityFind.n : 0; }
  int rowY(int i) { return CONTENT_Y + i * ROW_PITCH - scroll; }
  void render() override {
    frame.fillScreen(C.BG); drawStatusBar(); drawTitle("Choose a city");
    int n = count();
    if (!n) {
      const char *m = cityFind.state == 1 ? "Searching..." : cityFind.state == 2 ? "No city of that name" : netConnected() ? "Search failed" : "Wi-Fi is off";
      text(W / 2, (CONTENT_Y + H) / 2 - (cityFind.state == 1 ? 0 : 10), m, C.TEXT, F16, textdatum_t::middle_center);
      if (cityFind.state != 1) text(W / 2, (CONTENT_Y + H) / 2 + 12, cityFind.state == 2 ? "Go back and try another spelling" : "Go back and try again", C.DIM, F12, textdatum_t::middle_center);
      return;
    }
    frame.setClipRect(0, CONTENT_Y, W, H - CONTENT_Y);
    for (int i = 0; i < n; i++) {
      int y = rowY(i); if (y > H || y + ROW_H < CONTENT_Y) continue;
      card(MARGIN, y, ROW_W, ROW_H, pressed == i ? C.CARD2 : C.CARD, 10); int cy = y + ROW_H / 2;
      String nm = cityFind.hit[i].name, rg = cityFind.hit[i].region;
      frame.setFont(F16); while (nm.length() > 1 && frame.textWidth(nm) > ROW_W / 2 - 16) nm.remove(nm.length() - 1);
      int nw = frame.textWidth(nm); frame.setFont(F12);
      if (frame.textWidth(rg) > ROW_W - 24 - nw - 12 && rg.indexOf(',') > 0) rg = rg.substring(0, rg.indexOf(','));   // no room for both: the region says more than the country
      while (rg.length() > 1 && frame.textWidth(rg) > ROW_W - 24 - nw - 12) rg.remove(rg.length() - 1);
      text(MARGIN + 12, cy, nm.c_str(), C.TEXT, F16, textdatum_t::middle_left); text(W - MARGIN - 12, cy, rg.c_str(), C.DIM, F12, textdatum_t::middle_right);
    }
    frame.clearClipRect();
  }
  void tick() override { if (seen != cityFind.state) { seen = cityFind.state; dirty = true; } }   // the answer arrived
  int rowAt(int x, int y) { if (y < CONTENT_Y) return -1; for (int i = 0; i < count(); i++) if (hit(x, y, MARGIN, rowY(i), ROW_W, ROW_H)) return i; return -1; }
  void onDown(int x, int y) override { pressed = rowAt(x, y); if (pressed >= 0) dirty = true; }
  void onMove(int x, int y, int dx, int dy) override { pressed = -1; int maxScroll = max(0, CONTENT_Y + count() * ROW_PITCH - 4 + MARGIN - H); scroll = constrain(scroll - dy, 0, maxScroll); dirty = true; }
  void onUp(int x, int y) override { if (pressed >= 0) { pressed = -1; dirty = true; } }
  void onTap(int x, int y) override {
    int i = rowAt(x, y); pressed = -1; dirty = true; if (i < 0) return;
    const CityHit &c = cityFind.hit[i]; int comma = c.region.indexOf(',');
    String region = comma > 0 ? c.region.substring(0, comma) : c.region;   // "City, State": the country is left to the list
    cfg.place = region.length() ? c.name + ", " + region : c.name; cfg.placeLat = c.lat; cfg.placeLon = c.lon;
    cfgSave(); wxInvalidate(); wxRequest(); popScreens(3);   // past the entry and the places, to Settings
  }
} cityPickScreen;

// ---------- Location: typed entry (reached from the saved-places list). The name is searched, not taken as typed ----------
struct LocationEditScreen : Screen {
  String val; bool back = false;   // back: returning from the list of cities, what was typed stays
  const char *name() override { return "Location"; }
  void enter() override {
    if (!back) val = ""; back = false;
    kb.open(&val, false, [this]() {
      val.trim(); kb.close();
      if (!val.length()) { cfg.place = ""; cfg.placeLat = cfg.placeLon = 0; cfgSave(); wxInvalidate(); wxRequest(); popScreens(2); return; }
      back = true; cityRequest(val); pushScreen(&cityPickScreen);
    }, [this]() { dirty = true; });
  }
  void leave() override { kb.close(); }
  void render() override {
    frame.fillScreen(C.BG); drawStatusBar(); drawTitle("Other city");
    text(MARGIN, 59, "Search a city \xC2\xB7 blank = use IP", C.DIM, F12, textdatum_t::middle_left);
    drawField(MARGIN, 70, ROW_W, 36, val, false, "City name", 36); icon(MARGIN + 20, 88, IC_MAP_PIN, IC16, C.DIM);
    kb.draw();
  }
  void tick() override { static uint32_t last = 0; if (kb.tick()) dirty = true; if (millis() - last > 500) { last = millis(); dirty = true; } }
  void onTap(int x, int y) override { if (kb.tap(x, y)) dirty = true; }
} locationEditScreen;

// ---------- Location: saved places, automatic, or another city ----------
struct LocationScreen : Screen {
  static constexpr int NROWS = NPLACES + 2;   // Automatic, saved places, Other
  int scroll = 0, pressed = -1;
  const char *name() override { return "Location"; }
  void enter() override { pressed = -1; }
  int rowY(int i) { return CONTENT_Y + i * ROW_PITCH - scroll; }
  int selected() { if (!cfg.place.length()) return 0; int p = placeIndex(cfg.place); return p >= 0 ? p + 1 : NROWS - 1; }
  void render() override {
    frame.fillScreen(C.BG); drawStatusBar(); drawTitle("Location");
    frame.setClipRect(0, CONTENT_Y, W, H - CONTENT_Y);
    int sel = selected();
    for (int i = 0; i < NROWS; i++) {
      int y = rowY(i); if (y > H || y + ROW_H < CONTENT_Y) continue;
      card(MARGIN, y, ROW_W, ROW_H, pressed == i ? C.CARD2 : C.CARD, 10); int cy = y + ROW_H / 2;
      bool on = i == sel; uint16_t col = on ? C.ACCENT : C.TEXT;
      if (i == 0) { text(MARGIN + 12, cy, "Automatic", col, F16, textdatum_t::middle_left); text(CHEV_X - (on ? 18 : 8), cy, "from IP address", C.DIM, F12, textdatum_t::middle_right); }
      else if (i <= NPLACES) text(MARGIN + 12, cy, PLACES[i - 1].name, col, F16, textdatum_t::middle_left);
      else {
        text(MARGIN + 12, cy, "Other city", col, F16, textdatum_t::middle_left);
        String v = on ? cfg.place : "search by name"; frame.setFont(F12); while (v.length() > 1 && frame.textWidth(v) > W - 150) v.remove(v.length() - 1);
        text(CHEV_X - 18, cy, v.c_str(), C.DIM, F12, textdatum_t::middle_right); chevron(CHEV_X, cy, C.DIM);
      }
      if (on && i < NROWS - 1) icon(CHEV_X, cy, IC_CHECK, IC16, C.ACCENT);
    }
    frame.clearClipRect();
  }
  int rowAt(int x, int y) { if (y < CONTENT_Y) return -1; for (int i = 0; i < NROWS; i++) if (hit(x, y, MARGIN, rowY(i), ROW_W, ROW_H)) return i; return -1; }
  void onDown(int x, int y) override { pressed = rowAt(x, y); if (pressed >= 0) dirty = true; }
  void onMove(int x, int y, int dx, int dy) override { pressed = -1; int maxScroll = max(0, CONTENT_Y + NROWS * ROW_PITCH - 4 + MARGIN - H); scroll = constrain(scroll - dy, 0, maxScroll); dirty = true; }
  void onUp(int x, int y) override { if (pressed >= 0) { pressed = -1; dirty = true; } }
  void onTap(int x, int y) override {
    int i = rowAt(x, y); pressed = -1; dirty = true;
    if (i < 0) return;
    if (i == NROWS - 1) { locationEditScreen.back = false; pushScreen(&locationEditScreen); return; }
    String p = i == 0 ? String("") : String(PLACES[i - 1].name);
    if (p == cfg.place) return;
    cfg.place = p; cfg.placeLat = cfg.placeLon = 0; cfgSave(); wxInvalidate(); wxRequest();
  }
} locationScreen;

// ---------- Storage ----------
struct StorageScreen : Screen {
  uint32_t last = 0;
  const char *name() override { return "Storage"; }
  void enter() override { storageRetrySD(); dirty = true; }
  // volume card 296x76 r12, 12 px padding: glyph + title, 6 px bar, usage line
  void drawCard(int y, const char *title, bool present, bool active, uint64_t total, uint64_t used, const char *note) {
    card(MARGIN, y, ROW_W, 76, C.CARD, 12);
    int x = MARGIN + 12, r = W - MARGIN - 12;
    icon(x + 8, y + 22, IC_HARD_DRIVE, IC16, C.TEXT);
    text(x + 24, y + 22, title, C.TEXT, F16B, textdatum_t::middle_left);
    if (!present) {   // the only state worth a pill; the active volume is the one with the coloured bar
      frame.setFont(F12M); int pw = frame.textWidth("not found") + 16;
      frame.fillSmoothRoundRect(r - pw, y + 12, pw, 20, 10, C.CARD2);
      text(r - pw / 2, y + 22, "not found", C.DIM, F12M, textdatum_t::middle_center);
    }
    frame.fillSmoothRoundRect(x, y + 42, r - x, 6, 3, C.LINE);
    if (present && total) frame.fillSmoothRoundRect(x, y + 42, max(8, (int)(used * (r - x) / total)), 6, 3, active ? C.ACCENT : C.DIM);
    text(x, y + 65, present ? (bytesText(used) + " used of " + bytesText(total)).c_str() : note, C.DIM, F12, textdatum_t::middle_left);
  }
  void render() override {
    frame.fillScreen(C.BG); drawStatusBar(); drawTitle("Storage");
    uint64_t ft = 0, fu = 0; bool flash = storageFlash(ft, fu);
    drawCard(CONTENT_Y, "SD card", storageSD, storageSD, storageSD ? SD_MMC.totalBytes() : 0, storageSD ? SD_MMC.usedBytes() : 0, portrait() ? "insert a FAT32 card" : "insert a FAT32 card (up to 32 GB)");
    drawCard(CONTENT_Y + 84, "Internal flash", flash, bookFS == &LittleFS, ft, fu, "");
    text(W / 2, portrait() ? H - 17 : 227, portrait() ? "Uploads go to the active volume" : "Portal uploads go to the active volume", C.DIM, F12, textdatum_t::middle_center);
  }
  void tick() override { if (millis() - last > 3000) { last = millis(); storageRetrySD(); dirty = true; } }   // picks up a card inserted while open
} storageScreen;

// ---------- battery ----------
// The TP4054 charger has no status line: battery.h infers plugged/charging and corrects the level for the charger's lift.
struct BatteryScreen : Screen {
  uint32_t last = 0;
  const char *name() override { return "Battery"; }
  static const char *state() { return !bat.present ? "No battery" : bat.full ? "Full" : bat.charging ? "Charging" : "On battery"; }
  void kv(int cy, const char *k, String v) {
    text(MARGIN + 12, cy, k, C.DIM, F12, textdatum_t::middle_left);
    frame.setFont(F12); int kw = frame.textWidth(k); frame.setFont(F12M); while (v.length() > 1 && frame.textWidth(v) > ROW_W - 24 - kw - 8) v.remove(v.length() - 1);
    text(W - MARGIN - 12, cy, v.c_str(), C.TEXT, F12M, textdatum_t::middle_right);
  }
  void render() override {
    frame.fillScreen(C.BG); drawStatusBar(); drawTitle("Battery");
    // level card 296x68 r12: percent, state pill, 6 px bar
    int y = CONTENT_Y, x = MARGIN + 12, r = W - MARGIN - 12; bool up = bat.charging || bat.full;
    card(MARGIN, y, ROW_W, 68, C.CARD, 12);
    text(x, y + 26, bat.present ? (String(bat.pct) + "%").c_str() : "-", C.TEXT, F24B, textdatum_t::middle_left);
    frame.setFont(F12M); int pw = frame.textWidth(state()) + 16;
    frame.fillSmoothRoundRect(r - pw, y + 16, pw, 20, 10, up ? C.GREENBG : C.CARD2);
    text(r - pw / 2, y + 26, state(), up ? C.GREEN : C.DIM, F12M, textdatum_t::middle_center);
    frame.fillSmoothRoundRect(x, y + 50, r - x, 6, 3, C.LINE);
    if (bat.present) frame.fillSmoothRoundRect(x, y + 50, max(8, bat.pct * (r - x) / 100), 6, 3, up ? C.GREEN : bat.pct <= 20 ? C.RED : C.ACCENT);
    // details card: 4 rows of 20 px with hairlines
    y += 76; card(MARGIN, y, ROW_W, 92, C.CARD, 12);
    for (int i = 0; i < 4; i++) {
      int cy = y + 16 + i * 20; if (i < 3) frame.drawFastHLine(MARGIN + 12, cy + 9, ROW_W - 24, C.CARD2);
      switch (i) {
        case 0: kv(cy, "Voltage", String(bat.mv / 1000.0f, 2) + " V" + (bat.charging && !bat.cvSince && !portrait() ? " \xC2\xB7 cell about " + String((bat.mv - bat.lift) / 1000.0f, 2) + " V" : String(""))); break;
        case 1: { int m = bat.nh - 1; kv(cy, "Trend", m < 1 ? String("measuring...") : String(bat.trend > 0 ? "+" : "") + String(bat.trend) + " mV in " + String(m) + " min"); break; }
        case 2: { uint32_t mn = bat.t0 ? (millis() - bat.t0) / 60000 : 0; char t[16]; snprintf(t, sizeof t, "%lu:%02lu", (unsigned long)(mn / 60), (unsigned long)(mn % 60));
          kv(cy, portrait() ? "Since boot" : "Since power-on", bat.t0 ? String(bat.pct0) + (portrait() ? " to " : "% to ") + String(bat.pct) + "% in " + t : String("-")); break; }
        case 3: kv(cy, "Power", bat.host ? "USB, computer" : bat.usb ? "USB, charger" : "Battery"); break;
      }
    }
    if (portrait()) {   // two centred lines above the bottom edge
      text(W / 2, 288, bat.usb ? "While charging the level" : "Level is read from", C.DIM, F12, textdatum_t::middle_center);
      text(W / 2, 304, bat.usb ? "is an estimate" : "the cell voltage", C.DIM, F12, textdatum_t::middle_center);
    } else text(W / 2, 231, bat.usb ? "While charging the level is an estimate" : "Level is read from the cell voltage", C.DIM, F12, textdatum_t::middle_center);
  }
  void tick() override { if (millis() - last > 2000) { last = millis(); dirty = true; } }
} batteryScreen;

// ---------- Portal: where to browse to, and the pairing code a new browser must type (portal.h) ----------
extern bool pairShowing; extern uint32_t pairCode; void pairTick(); int pairLeft(); int pairCount(); void pairForgetAll();
struct PortalScreen : Screen {
  uint32_t last = 0;
  const char *name() override { return "Portal"; }
  void enter() override { pairShowing = true; pairTick(); }   // codes are only accepted while this screen is open
  void leave() override { pairShowing = false; }
  int rowY() { return H - 48; }
  void render() override {
    frame.fillScreen(C.BG); drawStatusBar(); drawTitle("Portal");
    card(MARGIN, CONTENT_Y, ROW_W, 44, C.CARD, 10);
    if (!netConnected()) {
      text(MARGIN + 12, CONTENT_Y + 22, "Connect Wi-Fi to use the portal", C.DIM, F12, textdatum_t::middle_left);
    } else {
      text(MARGIN + 12, CONTENT_Y + 14, "http://perch.local", C.TEXT, F12M, textdatum_t::middle_left);
      text(MARGIN + 12, CONTENT_Y + 30, ("or http://" + WiFi.localIP().toString()).c_str(), C.DIM, F12, textdatum_t::middle_left);
    }
    // the code, large, as two groups of three; a thin bar runs down as its minute passes
    int mid = (CONTENT_Y + 44 + rowY()) / 2; char c[8]; snprintf(c, sizeof c, "%03lu %03lu", (unsigned long)(pairCode / 1000), (unsigned long)(pairCode % 1000));
    text(W / 2, mid - 18, "Pairing code", C.DIM, F12M, textdatum_t::bottom_center);
    text(W / 2, mid + 14, c, C.TEXT, F40B, textdatum_t::baseline_center);
    int bw = 120, left = pairLeft(); frame.fillSmoothRoundRect(W / 2 - bw / 2, mid + 24, bw, 4, 2, C.LINE);
    if (left > 0) frame.fillSmoothRoundRect(W / 2 - bw / 2, mid + 24, max(4, bw * left / 60), 4, 2, C.ACCENT);
    card(MARGIN, rowY(), ROW_W, ROW_H, C.CARD, 10);
    textf(MARGIN + 12, rowY() + 18, C.TEXT, F16, textdatum_t::middle_left, pairCount() == 1 ? "%d browser paired" : "%d browsers paired", pairCount());
    if (pairCount()) text(W - MARGIN - 12, rowY() + 18, "Unpair all", C.RED, F12M, textdatum_t::middle_right);
  }
  void tick() override { pairTick(); if (millis() - last > 1000) { last = millis(); dirty = true; } }
  void onTap(int x, int y) override { if (pairCount() && y >= rowY() - 4 && x > W / 2) { pairForgetAll(); dirty = true; } }
} portalScreen;

void bookRelayout();   // app_book.h: the open book is laid out again when the screen turns
// ---------- main settings list (scrollable) ----------
struct SettingsScreen : Screen {
  static constexpr int Y0 = CONTENT_Y, NROWS = 16;
  static constexpr int TG_W = 92, TG_H = 44;
  #define SW_P (portrait() ? 16 : 22)             /* accent swatches: 16 px on a 22 px pitch, portrait 12 px on a 16 px pitch */   // accent swatches 22 px apart; 92x24 toggle, two 44 px halves
  #define SW_X0 (W - MARGIN - 10 - 5 * SW_P)   /* six swatches, the last 10 px from the card edge */
  #define SL_W (portrait() ? 64 : 120)         /* brightness slider, 12 px from the card's right edge */
  #define SL_X (W - MARGIN - 12 - SL_W)
  #define TG_X (W - MARGIN - 8 - TG_W)         /* toggle, 8 px from the card's right edge */
  enum { R_WIFI, R_LOC, R_BRIGHT, R_SLEEP, R_LIGHT, R_DEEP, R_UNITS, R_THEME, R_ACCENT, R_FLIP, R_SOUND, R_AMBIENT, R_BATTERY, R_STORAGE, R_PORTAL, R_ABOUT };
  static constexpr int SLEEP_STEPS[] = {0, 1, 2, 5, 10, 30};   // minutes; 0 = never
  static constexpr int LIGHT_STEPS[] = {0, 2, 5, 10, 30}, DEEP_STEPS[] = {0, 10, 30, 60, 120};   // battery sleep, minutes idle; 0 = never
  static int nextStep(const int *st, int n, int cur, int floor = 0) {   // the step after cur, skipping non-zero ones below floor
    int i = 0; while (i < n && st[i] != cur) i++;
    for (int k = 1; k <= n; k++) { int v = st[(i + k) % n]; if (!v || v >= floor) return v; }
    return 0;
  }
  static String mins(int m) { return !m ? String("Never") : m >= 60 ? String(m / 60) + " h" : String(m) + " min"; }
  bool dragBright = false; int scroll = 0; uint32_t last = 0;
  const char *name() override { return "Settings"; }
  void enter() override { scroll = 0; }
  int rowY(int i) { return Y0 + i * ROW_PITCH - scroll; }
  void tile(int y, uint16_t col) { frame.fillSmoothRoundRect(MARGIN + 10, y + 6, 24, 24, 6, col); }   // 24 px icon tile r6; glyph centre (34, y+18)
  int labelEnd = 56;   // right edge of the row label just drawn: portrait values are cut to what is left of the row
  void label(int cy, const char *t) { text(56, cy, t, C.TEXT, F16, textdatum_t::middle_left); frame.setFont(F16); labelEnd = 56 + frame.textWidth(t); }
  // portrait value chip: 24 high r12, at least 44 wide, 8 px from the card's right edge
  void chip(int y, const char *t) {
    frame.setFont(F12M); int w = max(44, (int)frame.textWidth(t) + 20), x = W - MARGIN - 8 - w;
    frame.fillSmoothRoundRect(x, y + 6, w, 24, 12, C.ACCENT); text(x + w / 2, y + 18, t, C.WHITE, F12M, textdatum_t::middle_center);
  }
  void toggle(int y, bool right, const char *l, const char *r) {
    if (portrait()) { chip(y, right ? r : l); return; }   // no room for both halves: one chip with the current choice; a tap on the row switches it
    frame.fillSmoothRoundRect(TG_X, y + 6, TG_W, 24, 12, C.CARD2);
    frame.fillSmoothRoundRect(TG_X + 2 + (right ? TG_H : 0), y + 8, TG_H, 20, 10, C.ACCENT);
    text(TG_X + 2 + TG_H / 2, y + 18, l, right ? C.DIM : C.WHITE, F12M, textdatum_t::middle_center);
    text(TG_X + 2 + TG_H + TG_H / 2, y + 18, r, right ? C.WHITE : C.DIM, F12M, textdatum_t::middle_center);
  }
  void value(int cy, String v, int maxw = 140, uint16_t col = 0) { if (portrait()) maxw = CHEV_X - 18 - labelEnd - 8; frame.setFont(F12); while (v.length() > 1 && frame.textWidth(v) > maxw) v.remove(v.length() - 1); text(CHEV_X - 18, cy, v.c_str(), col ? col : C.DIM, F12, textdatum_t::middle_right); }
  void render() override {
    frame.fillScreen(C.BG); drawStatusBar(); drawTitle("Settings");
    frame.setClipRect(0, Y0, W, H - Y0);
    for (int i = 0; i < NROWS; i++) {
      int y = rowY(i); if (y > H || y + ROW_H < Y0) continue;
      card(MARGIN, y, ROW_W, ROW_H, C.CARD, 10); int cy = y + ROW_H / 2, gx = 34, gy = y + 18;
      switch (i) {
        case R_WIFI:
          tile(y, C.BLUE); icon(gx, gy, IC_WIFI, IC14, C.WHITE);
          label(cy, "Wi-Fi");
          value(cy, !netEnabled() ? String("Off") : netConnected() ? WiFi.SSID() : cfg.ssid.length() ? cfg.ssid : "Off"); chevron(CHEV_X, cy, C.DIM); break;
        case R_LOC:
          tile(y, C.RED); glyphPin(gx, gy, C.WHITE, C.RED);
          label(cy, "Location");
          value(cy, cfg.place.length() ? cfg.place : "Automatic"); chevron(CHEV_X, cy, C.DIM); break;
        case R_BRIGHT: {
          tile(y, C.ORANGE); glyphSun(gx, gy, C.WHITE);
          label(cy, "Brightness");
          frame.fillSmoothRoundRect(SL_X, cy - 4, SL_W, 8, 4, C.LINE);
          int fill = (cfg.bright - BRIGHT_MIN) * SL_W / (BRIGHT_MAX - BRIGHT_MIN);
          frame.fillSmoothRoundRect(SL_X, cy - 4, fill, 8, 4, C.ORANGE); frame.fillSmoothCircle(SL_X + constrain(fill, 8, SL_W - 8), cy, 8, C.WHITE); break; }
        case R_SLEEP:
          tile(y, C.INDIGO); icon(gx, gy, IC_TIMER, IC14, C.WHITE);
          label(cy, "Display sleep");
          value(cy, cfg.sleepMin ? String(cfg.sleepMin) + " min" : "Never"); chevron(CHEV_X, cy, C.DIM); break;
        case R_LIGHT:
          tile(y, C.INDIGO); icon(gx, gy, IC_MOON_STAR, IC14, C.WHITE);
          label(cy, "Light sleep");
          value(cy, mins(cfg.lightMin)); chevron(CHEV_X, cy, C.DIM); break;
        case R_DEEP:
          tile(y, C.RED); icon(gx, gy, IC_POWER, IC14, C.WHITE);
          label(cy, "Deep sleep");
          value(cy, mins(cfg.deepMin)); chevron(CHEV_X, cy, C.DIM); break;
        case R_UNITS:
          tile(y, C.GREEN); glyphThermo(gx, gy, C.WHITE, C.GREEN);
          label(cy, "Temperature");
          toggle(y, cfg.fahrenheit, "\xC2\xB0" "C", "\xC2\xB0" "F"); break;
        case R_THEME:
          tile(y, C.INDIGO); glyphMoon(gx, gy, C.WHITE, C.INDIGO);
          label(cy, "Appearance");
          toggle(y, themeDark, "Light", "Dark"); break;
        case R_ACCENT:
          tile(y, C.ACCENT); icon(gx, gy, IC_PALETTE, IC14, C.WHITE);
          label(cy, "Accent");
          for (int i = 0; i < NACCENTS; i++) { int sx = SW_X0 + i * SW_P; uint16_t col = accentColor(i);
            if (portrait()) { if (i == cfg.accent) { frame.fillSmoothCircle(sx, cy, 8, C.TEXT); frame.fillSmoothCircle(sx, cy, 6, C.CARD); frame.fillSmoothCircle(sx, cy, 4, col); } else frame.fillSmoothCircle(sx, cy, 6, col); }
            else if (i == cfg.accent) { frame.fillSmoothCircle(sx, cy, 10, C.TEXT); frame.fillSmoothCircle(sx, cy, 8, C.CARD); frame.fillSmoothCircle(sx, cy, 6, col); }
            else frame.fillSmoothCircle(sx, cy, 8, col); }
          break;
        case R_FLIP:
          tile(y, C.SKY); glyphRotate(gx, gy, C.WHITE);
          label(cy, "Rotation");
          if (portrait()) chip(y, (String(cfg.rot * 90) + "\xC2\xB0").c_str()); else { value(cy, String(cfg.rot * 90) + "\xC2\xB0"); chevron(CHEV_X, cy, C.DIM); }
          break;
        case R_SOUND:
          tile(y, C.SKY); frame.fillRect(gx - 7, gy - 2, 4, 5, C.WHITE); frame.fillTriangle(gx - 4, gy - 3, gx + 1, gy - 7, gx + 1, gy + 7, C.WHITE); frame.fillTriangle(gx - 4, gy - 3, gx - 4, gy + 3, gx + 1, gy + 7, C.WHITE); frame.fillArc(gx + 1, gy, 6, 5, 310, 50, C.WHITE);
          label(cy, "Robo sounds");
          toggle(y, cfg.roboSound, "Off", "On"); break;
        case R_AMBIENT:
          tile(y, C.ORANGE); frame.fillSmoothRoundRect(gx - 7, gy - 6, 5, 8, 2, C.WHITE); frame.fillSmoothRoundRect(gx + 2, gy - 6, 5, 8, 2, C.WHITE); frame.fillArc(gx, gy + 2, 5, 4, 30, 150, C.WHITE);
          label(cy, portrait() ? "Screensaver" : "Robo screensaver");
          toggle(y, cfg.ambient, "Off", "On"); break;
        case R_BATTERY:
          tile(y, C.GREEN); icon(gx, gy, bat.charging ? IC_BATTERY_CHARGING : IC_BATTERY_FULL, IC14, C.WHITE);
          label(cy, "Battery");
          value(cy, bat.present ? String(bat.pct) + "%" + (portrait() ? "" : bat.charging ? " \xC2\xB7 charging" : bat.full ? " \xC2\xB7 full" : "") : String("none"), 140, portrait() && bat.usb ? C.GREEN : 0); chevron(CHEV_X, cy, C.DIM); break;
        case R_STORAGE:
          tile(y, C.GREEN); glyphDrive(gx, gy, C.WHITE, C.GREEN);
          label(cy, "Storage");
          value(cy, storageName()); chevron(CHEV_X, cy, C.DIM); break;
        case R_PORTAL:
          tile(y, C.BLUE); glyphLock(gx, gy, C.WHITE);
          label(cy, "Portal");
          value(cy, netConnected() ? "perch.local" : "offline"); chevron(CHEV_X, cy, C.DIM); break;
        case R_ABOUT:
          tile(y, C.DIM); glyphInfo(gx, gy, C.WHITE);
          label(cy, "About");
          chevron(CHEV_X, cy, C.DIM); break;
      }
    }
    frame.clearClipRect();
  }
  void setBrightFromX(int x) { cfg.bright = constrain(BRIGHT_MIN + (x - SL_X) * (BRIGHT_MAX - BRIGHT_MIN) / SL_W, BRIGHT_MIN, BRIGHT_MAX); lcd.setBrightness(cfg.bright); dirty = true; }
  int rowAt(int x, int y) { if (y < Y0) return -1; for (int i = 0; i < NROWS; i++) if (hit(x, y, MARGIN, rowY(i), ROW_W, ROW_H)) return i; return -1; }
  void onDown(int x, int y) override { dragBright = (rowAt(x, y) == R_BRIGHT && x > SL_X - 16); if (dragBright) setBrightFromX(x); }
  void onMove(int x, int y, int dx, int dy) override {
    if (dragBright) { setBrightFromX(x); return; }
    int maxScroll = max(0, Y0 + NROWS * ROW_PITCH - 4 + MARGIN - H); scroll = constrain(scroll - dy, 0, maxScroll); dirty = true;
  }
  void onUp(int x, int y) override { if (dragBright) { dragBright = false; cfgSave(); } }
  void onTap(int x, int y) override {
    switch (rowAt(x, y)) {
      case R_WIFI: pushScreen(&wifiScreen); break;
      case R_LOC: pushScreen(&locationScreen); break;
      case R_SLEEP: { int n = sizeof SLEEP_STEPS / sizeof *SLEEP_STEPS, i = 0; while (i < n && SLEEP_STEPS[i] != cfg.sleepMin) i++;   // tap cycles the timeout
        cfg.sleepMin = SLEEP_STEPS[(i + 1) % n]; cfgSave(); dirty = true; break; }
      case R_LIGHT: cfg.lightMin = nextStep(LIGHT_STEPS, 5, cfg.lightMin);
        if (cfg.deepMin && cfg.deepMin < cfg.lightMin) cfg.deepMin = nextStep(DEEP_STEPS, 5, 0, cfg.lightMin);   // deep sleep never comes before light sleep
        cfgSave(); dirty = true; break;
      case R_DEEP: cfg.deepMin = nextStep(DEEP_STEPS, 5, cfg.deepMin, cfg.lightMin); cfgSave(); dirty = true; break;
      case R_UNITS: cfg.fahrenheit = !cfg.fahrenheit; cfgSave(); dirty = true; break;
      case R_THEME: cfg.dark = !cfg.dark; applyTheme(cfg.dark); cfgSave(); dirty = true; break;
      case R_ACCENT: if (x >= SW_X0 - SW_P / 2) { cfg.accent = constrain((x - SW_X0 + SW_P / 2) / SW_P, 0, NACCENTS - 1); applyAccent(cfg.accent); cfgSave(); dirty = true; } break;
      case R_FLIP: cfg.rot = (cfg.rot + 1) & 3; applyRotation(cfg.rot); bookRelayout(); cfgSave(); scroll = constrain(scroll, 0, max(0, NROWS * ROW_PITCH - (H - Y0))); dirty = true; break;   // tap steps a quarter turn
      case R_SOUND: cfg.roboSound = !cfg.roboSound; cfgSave(); dirty = true; break;
      case R_AMBIENT: cfg.ambient = !cfg.ambient; cfgSave(); dirty = true; break;
      case R_BATTERY: pushScreen(&batteryScreen); break;
      case R_STORAGE: pushScreen(&storageScreen); break;
      case R_PORTAL: pushScreen(&portalScreen); break;
      case R_ABOUT: pushScreen(&aboutScreen); break;
    }
  }
  void tick() override { if (millis() - last > 2000) { last = millis(); dirty = true; } }
} settingsScreen;
