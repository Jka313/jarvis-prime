#pragma once
// ─── Shared Types ─────────────────────────────────────────────
struct TPoint { int x; int y; bool pressed; };
struct Victim { String name; String addr; int rssi; int type; };
struct WifiNet { String ssid; int rssi; uint8_t ch; bool enc; };
struct LogEntry { String msg; uint32_t ts; uint16_t col; };
struct JarvisState {
  String mood = "normal";
  String reply = "";
  String screen = "";
  bool   chaos = false;
  bool   busy  = false;
  int    mem   = 0;
  String time  = "--:--";
  String uptime = "0s";
  bool   console_online = true;
  int    spamSent = 0;
  int    ssidRots = 0;
  int    appleHits = 0;
};
