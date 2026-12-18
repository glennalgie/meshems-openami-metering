#ifdef ENABLE_WIFI
#include <Arduino.h>
#include <WiFiMulti.h>
#include <comms/wifi.h>
#include <time_utils.h>


#if __has_include(<secrets.h>)
  #include <secrets.h>
#else
  #include <secrets_example.h>
#endif

#ifndef WIFI_SSID
#define WIFI_SSID "EMSLab1"
#endif

#ifndef WIFI_PW
#define WIFI_PW "E@rthday2025"
#endif

#ifndef WIFI_IDENTITY
#define WIFI_IDENTITY ""
#endif

#ifndef WIFI_CONNECT_ATTEMPTS
#define WIFI_CONNECT_ATTEMPTS 10
#endif

#ifndef WIFI_RECONNECT_INTERVAL_MS
#define WIFI_RECONNECT_INTERVAL_MS 10000
#endif

#ifndef WIFI_MULTI_RUN_TIMEOUT_MS
#define WIFI_MULTI_RUN_TIMEOUT_MS 5000
#endif

#ifndef WIFI_DIRECT_CONNECT_TIMEOUT_MS
#define WIFI_DIRECT_CONNECT_TIMEOUT_MS 5000
#endif

#ifndef WIFI_DIRECT_RETRY_DELAY_MS
#define WIFI_DIRECT_RETRY_DELAY_MS 5000
#endif

#ifndef WIFI_DIAGNOSTIC_SCAN_ON_BOOT
#define WIFI_DIAGNOSTIC_SCAN_ON_BOOT 0
#endif

static WiFiMulti wifiMulti;
static bool wifiMultiConfigured = false;
static unsigned long lastWifiReconnectAttempt = 0;

// Up to 4 known networks (WIFI_SSID + optional WIFI_SSID_2/_3/_4 from
// secrets.h) that setup_wifi() scans for and picks between before
// connecting - ported from the equivalent esid/esid2/esid3 scan-and-select
// logic in NESL-admin/dtm-ems (branch dtm-ems-atm90E36, src/network/
// network.cpp's wifi_scan_and_select()/setup_wifi()). A NO_SSID_AVAIL
// connect failure then means "none of these are actually in range", not a
// bad password - and the richer per-network scan log below (RSSI, "<-
// configured" marker, weak-signal warning) makes that visible up front
// instead of only showing up as an opaque connect timeout.
//
// WPA2-Enterprise (WIFI_USERNAME/WIFI_IDENTITY) is NOT covered by this scan-
// and-select step - it keeps using the pre-existing addConfiguredAccessPoints()/
// WiFiMulti path unchanged (see the #ifndef WIFI_USERNAME guard in
// setup_wifi()), since enterprise association needs the identity parameter
// that path already carries and this one does not.
struct WifiCandidate {
  const char* ssid;
  const char* pass;
};

static void setup_utc_time() {
  configTime(0, 0, "pool.ntp.org", "time.nist.gov");
  const unsigned long syncStartedMs = millis();
  while (!utc_time_is_valid() && millis() - syncStartedMs < 10000) delay(100);
  Serial.printf("UTC time sync: %s\n", utc_time_is_valid() ? "OK" : "PENDING");
}

static const char* wifiStatusName(wl_status_t status) {
  switch (status) {
    case WL_IDLE_STATUS: return "idle";
    case WL_NO_SSID_AVAIL: return "ssid_unavailable";
    case WL_SCAN_COMPLETED: return "scan_completed";
    case WL_CONNECTED: return "connected";
    case WL_CONNECT_FAILED: return "connect_failed";
    case WL_CONNECTION_LOST: return "connection_lost";
    case WL_DISCONNECTED: return "disconnected";
    default: return "unknown";
  }
}

static const char* authModeName(wifi_auth_mode_t authMode) {
  switch (authMode) {
    case WIFI_AUTH_OPEN: return "open";
    case WIFI_AUTH_WEP: return "WEP";
    case WIFI_AUTH_WPA_PSK: return "WPA-PSK";
    case WIFI_AUTH_WPA2_PSK: return "WPA2-PSK";
    case WIFI_AUTH_WPA_WPA2_PSK: return "WPA/WPA2-PSK";
    case WIFI_AUTH_WPA2_ENTERPRISE: return "WPA2-Enterprise";
    case WIFI_AUTH_WPA3_PSK: return "WPA3-PSK";
    case WIFI_AUTH_WPA2_WPA3_PSK: return "WPA2/WPA3-PSK";
    case WIFI_AUTH_WAPI_PSK: return "WAPI-PSK";
    default: return "unknown";
  }
}

static void scanAndLogConfiguredNetworks() {
  Serial.println("wifi scan starting");
  const int networkCount = WiFi.scanNetworks(false, true);
  if (networkCount <= 0) {
    Serial.printf("wifi scan found %d networks\n", networkCount);
    WiFi.scanDelete();
    return;
  }

  bool foundDefault = false;
  Serial.printf("wifi scan found %d networks\n", networkCount);
  for (int i = 0; i < networkCount; ++i) {
    const String ssid = WiFi.SSID(i);
    if (ssid == WIFI_SSID) {
      foundDefault = true;
      const wifi_auth_mode_t authMode = WiFi.encryptionType(i);
      Serial.printf("wifi scan match: ssid=%s rssi=%d channel=%d auth=%s\n",
                    ssid.c_str(), WiFi.RSSI(i), WiFi.channel(i), authModeName(authMode));
      if (authMode == WIFI_AUTH_WPA2_ENTERPRISE) {
        Serial.println("wifi scan note: this AP is WPA2-Enterprise; password-only PSK credentials will not connect.");
      }
    }
  }

  if (!foundDefault) {
    Serial.printf("wifi scan did not find configured default SSID: %s\n", WIFI_SSID);
  }
  WiFi.scanDelete();
}

// Scans once, logs every visible network (RSSI/channel/auth, same
// authModeName() detail as scanAndLogConfiguredNetworks() above), marks any
// that match a configured candidate with "<- configured", warns if a
// matched network's signal is weak (below -85dBm is right at the edge of
// reliable association, so a connect failure there is a signal problem, not
// a bad password or wrong SSID), and returns the candidates[] index with
// the strongest RSSI among the matches, or -1 if none of the candidates are
// in range. Ported from dtm-ems's wifi_scan_and_select() (see the
// WifiCandidate doc comment above for the source).
static int wifi_scan_and_select(const WifiCandidate* candidates, uint8_t numCandidates) {
  Serial.println("wifi scan starting");
  const int networkCount = WiFi.scanNetworks(false, true);
  Serial.printf("wifi scan found %d networks\n", networkCount);

  int bestIdx = -1;
  int32_t bestRssi = 0;
  for (int i = 0; i < networkCount; ++i) {
    const String ssid = WiFi.SSID(i);
    const int32_t rssi = WiFi.RSSI(i);
    const wifi_auth_mode_t authMode = WiFi.encryptionType(i);

    int matched = -1;
    for (uint8_t c = 0; c < numCandidates; ++c) {
      if (candidates[c].ssid[0] != '\0' && ssid == candidates[c].ssid) {
        matched = c;
        break;
      }
    }

    Serial.printf("wifi scan: %d: ssid=%s rssi=%d channel=%d auth=%s%s\n",
                  i + 1, ssid.c_str(), rssi, WiFi.channel(i), authModeName(authMode),
                  matched >= 0 ? " <- configured" : "");

    if (matched >= 0 && rssi < -85) {
      Serial.printf("wifi scan warning: '%s' RSSI %d dBm is weak (below -85dBm), connection may be unreliable\n",
                    ssid.c_str(), rssi);
    }

    if (matched >= 0 && (bestIdx == -1 || rssi > bestRssi)) {
      bestIdx = matched;
      bestRssi = rssi;
    }
  }
  WiFi.scanDelete();
  return bestIdx;
}

static bool connectDefaultAccessPointOnce(int attempt, int totalAttempts) {
  Serial.printf("wifi direct connect attempt %d/%d: ssid=%s\n", attempt, totalAttempts, WIFI_SSID);
  WiFi.disconnect(false, false);
  delay(100);
  WiFi.begin(WIFI_SSID, WIFI_PW);

  const unsigned long start = millis();
  unsigned long lastLog = 0;
  wl_status_t status = WiFi.status();
  while (!wifi_client_connected() && millis() - start < WIFI_DIRECT_CONNECT_TIMEOUT_MS) {
    delay(250);
    status = WiFi.status();
    const unsigned long now = millis();
    if (now - lastLog >= 1000) {
      lastLog = now;
      Serial.printf("wifi direct connect pending: status=%s elapsed=%lu ms\n",
                    wifiStatusName(status), now - start);
    }
  }

  if (wifi_client_connected()) {
    Serial.printf("wifi direct connect done: ssid=%s ip=%s\n",
                  WiFi.SSID().c_str(), WiFi.localIP().toString().c_str());
    return true;
  }

  Serial.printf("wifi direct connect failed: status=%s\n", wifiStatusName(status));
  return false;
}

static bool connectDefaultAccessPoint() {
  for (int attempt = 1; attempt <= WIFI_CONNECT_ATTEMPTS; ++attempt) {
    if (connectDefaultAccessPointOnce(attempt, WIFI_CONNECT_ATTEMPTS)) {
      return true;
    }

    if (attempt < WIFI_CONNECT_ATTEMPTS) {
      Serial.printf("wifi direct retry wait: %lu ms\n", (unsigned long)WIFI_DIRECT_RETRY_DELAY_MS);
      delay(WIFI_DIRECT_RETRY_DELAY_MS);
    }
  }

  return false;
}

static void addConfiguredAccessPoints() {
  if (wifiMultiConfigured) {
    return;
  }

#if CONFIG_ESP_WIFI_ENTERPRISE_SUPPORT && defined(WIFI_USERNAME)
  wifiMulti.addAP(WIFI_SSID, WIFI_PW, WIFI_USERNAME, WIFI_IDENTITY);
#else
  wifiMulti.addAP(WIFI_SSID, WIFI_PW);
#endif

#if defined(WIFI_SSID_2) && defined(WIFI_PW_2)
  wifiMulti.addAP(WIFI_SSID_2, WIFI_PW_2);
#endif
#if defined(WIFI_SSID_3) && defined(WIFI_PW_3)
  wifiMulti.addAP(WIFI_SSID_3, WIFI_PW_3);
#endif
#if defined(WIFI_SSID_4) && defined(WIFI_PW_4)
  wifiMulti.addAP(WIFI_SSID_4, WIFI_PW_4);
#endif

  wifiMultiConfigured = true;
}

bool wifi_client_connected() {
  return WiFi.isConnected() && (WIFI_STA == (WiFi.getMode() & WIFI_STA));
}

// Function to get the IP address as a string
String get_wifi_ip() {
  if (wifi_client_connected()) {
    return WiFi.localIP().toString();
  }
  return "Not Connected";
}

// The SSID actually associated to right now - not necessarily WIFI_SSID
// (the primary/first-preference slot), since setup_wifi()'s scan-and-select
// step may have connected to WIFI_SSID_2/_3/_4 instead if that was the
// strongest visible configured network. Used for MQTT (subpanel_ENV) so the
// L2/L3 connectivity block shows which network is actually in use, not just
// which one is preferred.
String get_wifi_ssid() {
  if (wifi_client_connected()) {
    return WiFi.SSID();
  }
  return "";
}

bool setup_wifi() {
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.persistent(false);
  WiFi.setSleep(false);

#ifndef WIFI_USERNAME
  // Scan-and-select step, ported from dtm-ems (see the WifiCandidate doc
  // comment above) - skipped entirely for WPA2-Enterprise (WIFI_USERNAME
  // defined), which keeps using the addConfiguredAccessPoints()/WiFiMulti
  // path below exactly as before, since that path carries the identity
  // parameter this scan-and-select step does not.
  WifiCandidate candidates[4] = {
    { WIFI_SSID, WIFI_PW },
    { "", "" },
    { "", "" },
    { "", "" },
  };
#if defined(WIFI_SSID_2) && defined(WIFI_PW_2)
  candidates[1] = { WIFI_SSID_2, WIFI_PW_2 };
#endif
#if defined(WIFI_SSID_3) && defined(WIFI_PW_3)
  candidates[2] = { WIFI_SSID_3, WIFI_PW_3 };
#endif
#if defined(WIFI_SSID_4) && defined(WIFI_PW_4)
  candidates[3] = { WIFI_SSID_4, WIFI_PW_4 };
#endif

  int best = wifi_scan_and_select(candidates, 4);
  if (best >= 0) {
    const char* ssid = candidates[best].ssid;
    const char* pass = candidates[best].pass;
    Serial.printf("wifi connecting to '%s' (strongest visible configured network)\n", ssid);
    WiFi.disconnect(false, false);
    delay(100);
    WiFi.begin(ssid, pass);

    const unsigned long start = millis();
    unsigned long lastLog = 0;
    while (!wifi_client_connected() && millis() - start < WIFI_DIRECT_CONNECT_TIMEOUT_MS) {
      delay(250);
      const unsigned long now = millis();
      if (now - lastLog >= 1000) {
        lastLog = now;
        Serial.printf("wifi connect pending: status=%s elapsed=%lu ms\n",
                      wifiStatusName(WiFi.status()), now - start);
      }
    }

    if (wifi_client_connected()) {
      Serial.printf("wifi connect done: ssid=%s ip=%s gateway=%s dns=%s rssi=%d\n",
                    WiFi.SSID().c_str(), WiFi.localIP().toString().c_str(),
                    WiFi.gatewayIP().toString().c_str(), WiFi.dnsIP().toString().c_str(),
                    WiFi.RSSI());
      lastWifiReconnectAttempt = millis();
      setup_utc_time();
      return true;
    }
    Serial.printf("wifi connect to '%s' timed out: status=%s; falling back to direct/WiFiMulti connect\n",
                  ssid, wifiStatusName(WiFi.status()));
  } else {
    Serial.println("wifi scan: none of the configured SSIDs are visible; falling back to direct/WiFiMulti connect");
  }
#endif

  addConfiguredAccessPoints();

  if (connectDefaultAccessPoint()) {
    lastWifiReconnectAttempt = millis();
    setup_utc_time();
    return true;
  }

#if WIFI_DIAGNOSTIC_SCAN_ON_BOOT
  scanAndLogConfiguredNetworks();
#endif

  Serial.printf("wifi falling back to WiFiMulti, default SSID: %s\n", WIFI_SSID);
  int attemptsRemaining = 1;
  wl_status_t status = WiFi.status();
  while (!wifi_client_connected() && (attemptsRemaining-- > 0)) {
    status = (wl_status_t)wifiMulti.run(WIFI_MULTI_RUN_TIMEOUT_MS);
    if (wifi_client_connected() || status == WL_CONNECTED) {
      break;
    }
    delay(500);
    Serial.printf("wifi retry: status=%s ssid=%s\n", wifiStatusName(status), WIFI_SSID);
  }

  lastWifiReconnectAttempt = millis();
  Serial.printf("wifi: %s: %s\n",
                WiFi.SSID().length() ? WiFi.SSID().c_str() : WIFI_SSID,
                wifi_client_connected() ? WiFi.localIP().toString().c_str() : "FAILED");
  if (wifi_client_connected()) setup_utc_time();
  return wifi_client_connected();
}

void loop_wifi() {
  if (wifi_client_connected()) {
    return;
  }

  const unsigned long now = millis();
  if (now - lastWifiReconnectAttempt < WIFI_RECONNECT_INTERVAL_MS) {
    return;
  }

  lastWifiReconnectAttempt = now;
  addConfiguredAccessPoints();
  Serial.printf("wifi reconnecting with WiFiMulti, default SSID: %s\n", WIFI_SSID);
  wl_status_t status = (wl_status_t)wifiMulti.run(WIFI_MULTI_RUN_TIMEOUT_MS);
  if (!wifi_client_connected()) {
    Serial.printf("wifi reconnect pending: status=%s ssid=%s\n", wifiStatusName(status), WIFI_SSID);
  }
}

#endif // ENABLE_WIFI
