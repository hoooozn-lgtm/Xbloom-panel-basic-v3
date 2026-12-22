#include "panel_net.h"

#include <Arduino.h>
#include <algorithm>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <string.h>

namespace {

const char *HOST = "xbloom-panel";
const char *TZ_RIYADH = "<+03>-3";  // POSIX TZ: UTC+3, no daylight saving

Preferences prefs;
SemaphoreHandle_t mtx = nullptr;
bool g_ready = false;

// shared state (guarded by mtx where it's more than one word)
volatile net::Wifi g_state = net::Wifi::Off;
char g_ssid[33] = "", g_pass[65] = "", g_ip[16] = "", g_host[40] = "";
volatile bool g_join_req = false, g_forget_req = false, g_scan_req = false, g_scan_running = false;
volatile uint8_t g_disc_reason = 0;
uint32_t g_connect_started = 0;
net::Ap g_aps[24];
int g_n_aps = 0;
bool g_pref_clock = true, g_pref_night = false;
int g_pref_sleep = 3, g_pref_ccolor = 0, g_pref_brightness = 75;
bool g_mdns = false, g_ntp = false;

struct Lock {
  bool held = false;
  Lock() {
    if (mtx) held = xSemaphoreTake(mtx, portMAX_DELAY) == pdTRUE;
  }
  ~Lock() {
    if (held && mtx) xSemaphoreGive(mtx);
  }
};

// OTA is intentionally not exposed over HTTP on the 4 MB single-slot build.
// A future OTA implementation must add signed image verification, authenticated
// access, and a safe partition/rollback layout before enabling a network endpoint.
void start_services() {
  if (!g_mdns && MDNS.begin(HOST)) {
    g_mdns = true;
  }
  if (!g_ntp) {
    configTzTime(TZ_RIYADH, "pool.ntp.org", "time.google.com", "time.cloudflare.com");
    g_ntp = true;
  }
}

// ---------------------------------------------------------------------------
// Wi-Fi
// ---------------------------------------------------------------------------
void on_wifi_event(WiFiEvent_t ev, WiFiEventInfo_t info) {
  if (ev == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) g_disc_reason = info.wifi_sta_disconnected.reason;
  if (ev == ARDUINO_EVENT_WIFI_STA_GOT_IP) g_disc_reason = 0;
}

void do_join() {
  WiFi.mode(WIFI_STA);
  WiFi.setHostname(HOST);
  WiFi.setAutoReconnect(true);
  WiFi.disconnect(false, false);
  char s[33], p[65];
  {
    Lock l;
    strlcpy(s, g_ssid, sizeof s);
    strlcpy(p, g_pass, sizeof p);
  }
  g_disc_reason = 0;
  g_connect_started = millis();
  g_state = net::Wifi::Connecting;
  WiFi.begin(s, p[0] ? p : nullptr);
}

void do_scan() {
  if (WiFi.getMode() == WIFI_OFF) WiFi.mode(WIFI_STA);
  g_scan_running = true;
  int n = WiFi.scanNetworks(false, false);
  Lock l;
  g_n_aps = 0;
  for (int i = 0; i < n && g_n_aps < 24; ++i) {
    String s = WiFi.SSID(i);
    if (!s.length()) continue;
    bool dup = false;
    for (int k = 0; k < g_n_aps; ++k)
      if (s == g_aps[k].ssid) { dup = true; break; }
    if (dup) continue;  // results come strongest first, keep that one
    strlcpy(g_aps[g_n_aps].ssid, s.c_str(), sizeof g_aps[0].ssid);
    g_aps[g_n_aps].rssi = (int8_t)WiFi.RSSI(i);
    g_aps[g_n_aps].secure = WiFi.encryptionType(i) != WIFI_AUTH_OPEN;
    ++g_n_aps;
  }
  WiFi.scanDelete();
  g_scan_running = false;
}

void update_state() {
  if (g_state == net::Wifi::Off) return;
  if (WiFi.status() == WL_CONNECTED) {
    if (g_state != net::Wifi::Connected) {
      Lock l;
      strlcpy(g_ip, WiFi.localIP().toString().c_str(), sizeof g_ip);
      g_state = net::Wifi::Connected;
      Serial.printf("[wifi] connected, %s\n", g_ip);
    }
    start_services();
    return;
  }
  if (g_state == net::Wifi::Connected) {  // dropped; auto-reconnect keeps trying
    Lock l;
    g_ip[0] = 0;
    g_state = net::Wifi::Connecting;
    g_connect_started = millis();
  }
  const uint8_t r = g_disc_reason;
  const bool auth_fail = r == WIFI_REASON_AUTH_FAIL || r == WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT ||
                         r == WIFI_REASON_HANDSHAKE_TIMEOUT || r == WIFI_REASON_MIC_FAILURE ||
                         r == WIFI_REASON_AUTH_EXPIRE;
  if (g_state == net::Wifi::Connecting && millis() - g_connect_started > 12000) {
    if (auth_fail) g_state = net::Wifi::WrongPassword;
    else if (r == WIFI_REASON_NO_AP_FOUND) g_state = net::Wifi::NotFound;
  }
}

void net_task(void *) {
  for (;;) {
    if (g_forget_req) {
      g_forget_req = false;
      WiFi.disconnect(true, true);
      WiFi.mode(WIFI_OFF);
      {
        Lock l;
        g_ssid[0] = g_pass[0] = g_ip[0] = 0;
      }
      {
        Lock l;
        prefs.remove("ssid");
        prefs.remove("pass");
      }
      g_state = net::Wifi::Off;
    }
    if (g_join_req) {
      g_join_req = false;
      do_join();
    }
    if (g_scan_req) {
      g_scan_req = false;
      do_scan();
    }
    update_state();
    vTaskDelay(pdMS_TO_TICKS(20));
  }
}

}  // namespace

namespace net {

void begin() {
  if (g_ready) return;
  mtx = xSemaphoreCreateMutex();
  if (!mtx) {
    Serial.println("[wifi] mutex allocation failed; networking disabled");
    return;
  }
  if (!prefs.begin("panel", false)) {
    Serial.println("[wifi] preferences initialization failed; networking disabled");
    vSemaphoreDelete(mtx);
    mtx = nullptr;
    return;
  }
  g_pref_clock = prefs.getBool("clock", true);
  g_pref_night = prefs.getBool("night", false);
  g_pref_sleep = prefs.getInt("sleep", 3);
  g_pref_ccolor = prefs.getInt("ccolor", 0);
  g_pref_brightness = std::max(10, std::min(100, prefs.getInt("brightness", 75)));
  String s = prefs.getString("ssid", ""), p = prefs.getString("pass", "");
  strlcpy(g_ssid, s.c_str(), sizeof g_ssid);
  strlcpy(g_pass, p.c_str(), sizeof g_pass);
  snprintf(g_host, sizeof g_host, "%s.local", HOST);
  WiFi.onEvent(on_wifi_event);
  if (g_ssid[0]) g_join_req = true;
  else WiFi.mode(WIFI_OFF);
  if (xTaskCreatePinnedToCore(net_task, "net", 8192, nullptr, 2, nullptr, 0) != pdPASS) {
    Serial.println("[wifi] task creation failed; networking disabled");
    prefs.end();
    vSemaphoreDelete(mtx);
    mtx = nullptr;
    g_state = Wifi::Off;
    return;
  }
  g_ready = true;
}

Wifi state() { return g_state; }
const char *ssid() {
  static char snapshot[sizeof g_ssid];
  Lock l;
  strlcpy(snapshot, g_ssid, sizeof snapshot);
  return snapshot;
}
const char *ip() {
  static char snapshot[sizeof g_ip];
  Lock l;
  strlcpy(snapshot, g_ip, sizeof snapshot);
  return snapshot;
}
const char *hostname() { return g_host; }
bool has_saved_network() { Lock l; return g_ssid[0] != 0; }

void join(const char *s, const char *p) {
  if (!g_ready || !s || !*s) return;
  {
    Lock l;
    strlcpy(g_ssid, s, sizeof g_ssid);
    strlcpy(g_pass, p ? p : "", sizeof g_pass);
  }
  {
    Lock l;
    if (prefs.putString("ssid", s) == 0 || prefs.putString("pass", p ? p : "") == 0) {
      Serial.println("[wifi] warning: failed to persist network credentials");
    }
  }
  g_state = Wifi::Connecting;
  g_join_req = true;
}

void forget() { if (g_ready) g_forget_req = true; }

void scan_start() {
  if (!g_ready) return;
  g_scan_running = true;
  g_scan_req = true;
}
bool scan_running() { return g_scan_running; }
int scan_results(Ap *out, int max) {
  if (!g_ready || !out || max <= 0) return 0;
  Lock l;
  int n = min(max, g_n_aps);
  memcpy(out, g_aps, n * sizeof(Ap));
  return n;
}

bool time_valid() {
  time_t now = time(nullptr);
  return now > 1735689600;  // after 2025-01-01: NTP has answered
}
bool local_time(struct tm *out) {
  if (!time_valid()) return false;
  time_t now = time(nullptr);
  localtime_r(&now, out);
  return true;
}

void update_page(bool) {}  // OTA is disabled on the single-slot 4 MB target.
Upd update_state() { return Upd::Idle; }
int update_progress() { return 0; }
const char *update_error() { return "OTA is disabled on the 4 MB single-slot build"; }

bool pref_clock() { return g_pref_clock; }
void set_pref_clock(bool on) { Lock l; g_pref_clock = on; if (!prefs.putBool("clock", on)) Serial.println("[wifi] failed to save clock preference"); }
bool pref_night_off() { return g_pref_night; }
void set_pref_night_off(bool on) { Lock l; g_pref_night = on; if (!prefs.putBool("night", on)) Serial.println("[wifi] failed to save night preference"); }
int pref_sleep_min() { return g_pref_sleep; }
void set_pref_sleep_min(int m) { Lock l; g_pref_sleep = m; if (!prefs.putInt("sleep", m)) Serial.println("[wifi] failed to save sleep preference"); }
int pref_clock_color() { return g_pref_ccolor; }
void set_pref_clock_color(int c) { Lock l; g_pref_ccolor = c; if (!prefs.putInt("ccolor", c)) Serial.println("[wifi] failed to save clock colour preference"); }
int pref_brightness() { return g_pref_brightness; }
void set_pref_brightness(int percent) {
  const int value = std::max(10, std::min(100, percent));
  Lock l;
  g_pref_brightness = value;
  if (!prefs.putInt("brightness", value)) Serial.println("[wifi] failed to save backlight brightness");
}

}  // namespace net
