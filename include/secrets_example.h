#pragma once

// Copy this file to secrets.h and fill in your credentials.
// secrets.h is gitignored and must never be committed.

#define WIFI_SSID "EMSLab1"
#define WIFI_PW "E@rthday2025"

// Optional 2nd/3rd (and 4th) known networks. setup_wifi() (src/comms/wifi.cpp)
// scans once and connects directly to whichever of these is actually visible
// with the strongest RSSI - logged per-network with a "<- configured" marker
// and a weak-signal warning below -85dBm, so a connect failure shows up as
// "not in range" rather than looking like a bad password. Leave undefined to
// keep single-SSID behavior unchanged (the existing WiFiMulti fallback below
// still only has WIFI_SSID configured too, in that case).
// #define WIFI_SSID_2 "SecondNetwork"
// #define WIFI_PW_2   "its-password"
// #define WIFI_SSID_3 "ThirdNetwork"
// #define WIFI_PW_3   "its-password"

// Broker settings deliberately live in include/core/config.h, not here.
// config.h defaults to the shiftr.io public broker behind #ifndef guards, so
// defining MQTT_SERVER / MQTT_USER / MQTT_PW in your own secrets.h overrides
// them. Duplicating them in this example file only creates two places to
// disagree about which broker is in use.
