/*
  ================================================================
   J.A.R.V.I.S  CONSOLE  v2.0  —  HOME BASE
   CYD 2.4"  (ESP32 + ILI9341 320×240 + XPT2046)
  ================================================================
   ✦ ميزات v2.0 الجديدة:
   ─ 5 تبويبات: DASH / BT / WIFI / CMD / LOGS
   ─ DASH: معلومات JARVIS اللحظية + مزاج + اب تايم + ضحايا
   ─ BT: قائمة ضحايا بلوتوث مع رسم بار الإشارة وأيقونات الأنواع
   ─ WIFI: شبكات WiFi مع قوة الإشارة وحالة التشفير
   ─ CMD: أوامر سريعة + ماكرو ذكية + إدخال نص للـ AI
   ─ LOGS: سجل الأحداث اللحظية من JARVIS + timestamp
   ─ نبضة JARVIS: كل 3 ثواني يطلب حالته
   ─ BLE SPAM control: اختيار النوع من CONSOLE
   ─ تنبيه صوتي (buzzer) عند CHAOS start
   ─ واجهة ضبط: IP جارفس + شبكة WiFi
  ================================================================
*/

#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <TFT_eSPI.h>
#include <SPI.h>
#include <PubSubClient.h>
#include <BLEDevice.h>
#include <BLEScan.h>
#include <BLEAdvertisedDevice.h>

// ─── Core type — defined here so Arduino preprocessor sees it first ───────────
struct TPoint { int x; int y; bool pressed; };

// ─── Hardware CYD ────────────────────────────────────────────
#define TOUCH_CS  33
#define TOUCH_IRQ 36
#define BUZZER    27   // اختياري — رجل GPIO27 للبازر

// ─── Screen ─────────────────────────────────────────────────
#define SCR_W 320
#define SCR_H 240
#define TAB_H  28
#define CONTENT_Y (TAB_H)
#define CONTENT_H (SCR_H - TAB_H - 20)  // 20 للـ status bar في الأسفل
#define STATUS_Y  (SCR_H - 20)

TFT_eSPI tft = TFT_eSPI();
TFT_eSprite spr = TFT_eSprite(&tft);

// ─── Colors ─────────────────────────────────────────────────
#define C_BG     0x0000
#define C_EYE    0x07FF
#define C_WHITE  0xFFFF
#define C_DIM    0x52AA
#define C_ACC    0xFD20
#define C_GREEN  0x07E0
#define C_RED    0xF800
#define C_YELLOW 0xFFE0
#define C_PINK   0xF81F
#define C_PURPLE 0x780F
#define C_ORANGE 0xFC00
#define C_TEAL   0x0410
#define C_GOLD   0xFEA0
#define C_BLUE   0x001F
#define C_BLACK  0x0000
#define C_DARKG  0x0320
#define C_PANEL  0x0820

// ─── Tabs ───────────────────────────────────────────────────
enum Tab { T_DASH, T_BT, T_WIFI, T_CMD, T_LOGS, T_MIND, T_COUNT };
Tab curTab = T_DASH;
const char *TAB_NAMES[] = {"DASH","BT","WIFI","CMD","LOGS","AI"};
uint16_t TAB_COLORS[] = {C_EYE, C_RED, C_GREEN, C_ORANGE, C_PURPLE, C_GOLD};

// ─── Config ─────────────────────────────────────────────────
Preferences prefs;
String cfgSsid, cfgPass, cfgPrimeIP;

// ─── MQTT (التواصل البعيد مع PRIME) ─────────────────────────
#define MQTT_HOST   "broker.hivemq.com"
#define MQTT_PORT   1883
#define MQTT_CLIENT "jarvis-console"
#define MQTT_TOPIC_CMD   "jarvis/cmd"       // يرسل أوامر لـ PRIME
#define MQTT_TOPIC_STATE "jarvis/state"     // يستقبل حالة PRIME
#define MQTT_TOPIC_REPLY "jarvis/reply"     // يستقبل ردود AI
#define MQTT_TOPIC_EVENT "jarvis/event"     // يستقبل الأحداث

WiFiClient mqttWifi;
PubSubClient mqttClient(mqttWifi);
uint32_t lastMqttRecon = 0;
bool mqttRemoteMode = false;  // true = نتواصل عبر MQTT لا HTTP

// ─── Web server ──────────────────────────────────────────────
WebServer server(80);

// ─── JARVIS State ────────────────────────────────────────────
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
JarvisState js;

// ─── Victims ────────────────────────────────────────────────
struct Victim {
  String name, addr;
  int rssi;
  int type; // 0=unknown,1=Apple,2=Android,3=Windows,4=other
};
#define VICTIM_MAX 50
Victim victims[VICTIM_MAX];
int victimCount = 0;

// ─── WiFi Nets ───────────────────────────────────────────────
struct WifiNet {
  String ssid;
  int rssi;
  uint8_t ch;
  bool enc;
};
#define WIFI_MAX 25
WifiNet wifiNets[WIFI_MAX];
int wifiNetCount = 0;

// ─── Network Device Discovery ────────────────────────────────
struct NetDevice {
  String ip;
  String name;      // hostname أو "JARVIS-PRIME"
  bool   isPrime;   // هل هو JARVIS PRIME؟
  uint32_t lastSeen;
};
#define NETDEV_MAX 20
NetDevice netDevices[NETDEV_MAX];
int netDevCount = 0;
bool netScanBusy = false;
uint32_t lastNetScan = 0;

// ─── Forward declarations ─────────────────────────────────────
void sendToPrimeMQTT(const String &cmd, const String &key, const String &val);
void sendToPrime(const String &cmd, const String &key, const String &val);
void addLog(const String &msg, uint16_t col);
// ─────────────────────────────────────────────────────────────

void netScanPing(){
  // نمسح /24 subnet بسرعة (أول 50 IP)
  if(WiFi.status()!=WL_CONNECTED) return;
  netScanBusy = true;
  netDevCount = 0;
  IPAddress base = WiFi.localIP();
  base[3] = 1;
  for(int i=1;i<=60&&netDevCount<NETDEV_MAX;i++){
    IPAddress target = WiFi.localIP();
    target[3] = i;
    // تخطى نفسك
    if(target==WiFi.localIP()) continue;
    WiFiClient c;
    c.setTimeout(80);
    if(c.connect(target,80)){
      // جرب /api/state (JARVIS PRIME endpoint)
      c.print("GET /api/state HTTP/1.0\r\nHost: x\r\nConnection: close\r\n\r\n");
      uint32_t t0=millis();
      String resp="";
      while(millis()-t0<300 && c.connected()){
        if(c.available()) resp+=(char)c.read();
      }
      c.stop();
      bool isPrime = resp.indexOf("\"mood\"")>=0 || resp.indexOf("jarvis")>=0;
      netDevices[netDevCount++] = {
        target.toString(),
        isPrime?"JARVIS-PRIME":"device",
        isPrime, millis()/1000
      };
      if(isPrime && !cfgPrimeIP.length()){
        // اكتشف PRIME تلقائياً
        cfgPrimeIP = target.toString();
        addLog("PRIME found: "+cfgPrimeIP, C_GOLD);
      }
    }
  }
  netScanBusy = false;
}

// ─── Known Devices & Proximity Alert ─────────────────────────
// CONSOLE يراقب BLE + WiFi للتعرف على الأجهزة المحفوظة
struct KnownDevice {
  String mac;    // MAC address (BLE أو WiFi)
  String name;   // اسم مخصص
  bool   alert;  // ينبّه لما يظهر؟
  bool   nearby; // موجود الحين؟
  int    rssi;
  uint32_t lastSeen;
};
#define KNOWN_MAX 10
KnownDevice knownDevices[KNOWN_MAX];
int knownCount = 0;

// أضف جهاز معروف (تحفظ في Preferences)
void addKnownDevice(const String &mac, const String &name, bool alert=true){
  if(knownCount>=KNOWN_MAX) return;
  knownDevices[knownCount++] = {mac, name, alert, false, -100, 0};
}

// ابحث عن جهاز معروف بالـ MAC
int findKnown(const String &mac){
  for(int i=0;i<knownCount;i++)
    if(knownDevices[i].mac.equalsIgnoreCase(mac)) return i;
  return -1;
}

// BLE scan لاكتشاف الأجهزة القريبة
BLEScan *bleScan = nullptr;
bool    bleScanBusy = false;
uint32_t lastBleScan = 0;

class ProxCallback : public BLEAdvertisedDeviceCallbacks {
  void onResult(BLEAdvertisedDevice dev) override {
    String mac = String(dev.getAddress().toString().c_str());
    int    rssi = dev.getRSSI();
    // Check known list
    int idx = findKnown(mac);
    if(idx>=0){
      bool wasNearby = knownDevices[idx].nearby;
      knownDevices[idx].nearby  = (rssi > -80);
      knownDevices[idx].rssi    = rssi;
      knownDevices[idx].lastSeen= millis()/1000;
      if(!wasNearby && knownDevices[idx].nearby && knownDevices[idx].alert){
        // جهاز معروف اقترب!
        addLog("NEAR: "+knownDevices[idx].name, C_GOLD);
        tone(BUZZER,1000,80); delay(100); tone(BUZZER,1200,80);
        // أعلم PRIME
        sendToPrime("known_device","name",knownDevices[idx].name);
      }
    }
    // أيضاً ابحث في netDevices لو تعرفنا عليه قبل
    mac.toUpperCase();
  }
};
ProxCallback proxCb;

void startBleScan(){
  if(bleScanBusy) return;
  uint32_t now=millis();
  if(now-lastBleScan<30000) return; // كل 30 ثانية
  lastBleScan=now;
  if(!bleScan){
    BLEDevice::init("JARVIS-CONSOLE");
    bleScan = BLEDevice::getScan();
    bleScan->setAdvertisedDeviceCallbacks(&proxCb, true);
    bleScan->setActiveScan(false);
    bleScan->setInterval(80);
    bleScan->setWindow(70);
  }
  bleScanBusy=true;
  bleScan->start(3, [](BLEScanResults r){ bleScanBusy=false; }, false);
}

// ─── Logs ───────────────────────────────────────────────────
#define LOG_MAX 30
struct LogEntry { String msg; uint32_t ts; uint16_t col; };
LogEntry logs[LOG_MAX];
int logCount = 0;
int logScroll = 0;

void addLog(const String &msg, uint16_t col = C_EYE){
  if(logCount >= LOG_MAX){
    for(int i=1;i<LOG_MAX;i++) logs[i-1]=logs[i];
    logCount--;
  }
  logs[logCount++] = {msg, millis()/1000, col};
  if(curTab == T_LOGS) logScroll = max(0, logCount - 7);
}

// ─── Touch ──────────────────────────────────────────────────
TPoint readTouch(){
  if(digitalRead(TOUCH_IRQ)!=LOW) return {0,0,false};
  SPI.beginTransaction(SPISettings(2000000,MSBFIRST,SPI_MODE0));
  digitalWrite(TOUCH_CS,LOW);
  auto rd=[&](uint8_t cmd)->uint16_t{
    SPI.transfer(cmd);
    uint16_t v=(SPI.transfer(0)<<8)|SPI.transfer(0);
    return v>>3;
  };
  uint16_t rx=rd(0xD0), ry=rd(0x90);
  digitalWrite(TOUCH_CS,HIGH);
  SPI.endTransaction();
  // Calibrate CYD 2.4"
  int x = map(rx, 400, 3700, 0, SCR_W);
  int y = map(ry, 320, 3800, 0, SCR_H);
  x = constrain(x,0,SCR_W-1);
  y = constrain(y,0,SCR_H-1);
  return {x, y, true};
}

uint32_t touchT = 0;
bool touchHandled = false;

// ─── Helper: Signal bar ──────────────────────────────────────
void drawSigBar(int x, int y, int rssi, int bw=28, int bh=7){
  int pct = max(0,min(100,(rssi+100)*2));
  uint16_t col = pct>60?C_GREEN:(pct>30?C_YELLOW:C_RED);
  spr.drawRect(x,y,bw,bh,C_DIM);
  spr.fillRect(x+1,y+1,(bw-2)*pct/100,bh-2,col);
}

uint16_t moodColor(const String &m){
  if(m=="happy"||m=="love"||m=="excited") return C_GREEN;
  if(m=="angry"||m=="chaos") return C_RED;
  if(m=="sad"||m=="sleepy") return C_BLUE;
  if(m=="smug") return C_PURPLE;
  if(m=="surprised") return C_YELLOW;
  return C_EYE;
}

String moodEmoji(const String &m){
  if(m=="happy") return ":)";
  if(m=="angry") return ">:(";
  if(m=="sad") return ":(";
  if(m=="love") return "<3";
  if(m=="excited") return ":D";
  if(m=="sleepy") return "-_-";
  if(m=="chaos") return "X_X";
  if(m=="surprised") return ":O";
  if(m=="smug") return ";)";
  return ":|";
}

const char *typeIcon(int t){
  if(t==1) return "[A]"; // Apple
  if(t==2) return "[G]"; // Google/Android
  if(t==3) return "[W]"; // Windows
  return "[?]";
}

uint16_t typeColor(int t){
  if(t==1) return C_WHITE;
  if(t==2) return C_GREEN;
  if(t==3) return C_BLUE;
  return C_DIM;
}

// ─── Setup Portal ────────────────────────────────────────────
void startAP(){
  WiFi.mode(WIFI_AP);
  WiFi.softAP("JARVIS-Console");
  server.on("/",HTTP_GET,[](){
    String h="<!DOCTYPE html><html dir='rtl'><head><meta charset='utf-8'><meta name='viewport' content='width=device-width,initial-scale=1'><title>CONSOLE Setup</title>";
    h+="<style>body{font-family:system-ui,sans-serif;background:#06090d;color:#ddeeff;max-width:400px;margin:auto;padding:16px}";
    h+=".c{background:#0d1520;border-radius:12px;padding:14px;margin:10px 0}input{width:100%;padding:10px;border-radius:8px;border:1px solid #15283a;background:#080f18;color:#ddeeff;font-size:15px;margin:4px 0;box-sizing:border-box}button{width:100%;padding:12px;border-radius:10px;background:#00e5ff;color:#001;font-weight:bold;border:0;cursor:pointer}h1{text-align:center;color:#00e5ff}</style></head><body>";
    h+="<h1>JARVIS CONSOLE Setup</h1>";
    h+="<form method='POST' action='/save'>";
    h+="<div class='c'><label>WiFi SSID</label><input name='ssid' placeholder='اسم الشبكة' value='"+cfgSsid+"'>";
    h+="<label>Password</label><input name='pass' type='password' placeholder='باسورد WiFi'></div>";
    h+="<div class='c'><label>JARVIS PRIME IP</label><input name='prime_ip' placeholder='192.168.69.xxx' value='"+cfgPrimeIP+"'></div>";
    h+="<button>حفظ وتشغيل</button></form></body></html>";
    server.send(200,"text/html; charset=utf-8",h);
  });
  server.on("/save",HTTP_POST,[](){
    String s=server.arg("ssid"),p=server.arg("pass"),ip=server.arg("prime_ip");
    if(s.length()) prefs.putString("ssid",s);
    if(p.length()) prefs.putString("pass",p);
    if(ip.length()) prefs.putString("prime_ip",ip);
    server.send(200,"text/html","<meta charset='utf-8'>انحفظ! إعادة تشغيل...");
    delay(1200); ESP.restart();
  });
  server.begin();
}

// ─── MQTT Console ────────────────────────────────────────────
void consoleMqttCallback(char *topic, byte *payload, unsigned int len){
  String msg;
  for(unsigned int i=0;i<len;i++) msg+=(char)payload[i];
  String topicStr(topic);
  JsonDocument d;
  if(deserializeJson(d,msg)) return;
  String ev = d["event"]|"";

  // ─── jarvis/victims — قائمة ضحايا BLE من PRIME ─────────────
  if(topicStr=="jarvis/victims"){
    victimCount=0;
    JsonArray arr = d["list"].as<JsonArray>();
    for(JsonObject v : arr){
      if(victimCount>=VICTIM_MAX) break;
      victims[victimCount++]={
        v["n"].as<String>(),
        v["a"].as<String>(),
        v["r"].as<int>(),
        v["t"].as<int>()
      };
    }
    addLog("BT sync: "+String(victimCount)+" victims",C_PINK);
    return;
  }
  // ─── jarvis/mood — sync مزاج PRIME ──────────────────────────
  if(topicStr=="jarvis/mood"){
    if(d["mood"].is<const char*>()) js.mood=d["mood"].as<String>();
    if(d["chaos"].is<bool>()) js.chaos=d["chaos"].as<bool>();
    return;
  }

  // Update state from MQTT
  js.console_online = true;
  if(d["chaos"].is<bool>()) js.chaos = d["chaos"].as<bool>();
  if(d["mood"].is<const char*>()) js.mood = d["mood"].as<String>();
  if(d["mem"].is<int>()) js.mem = d["mem"].as<int>();
  if(d["time"].is<const char*>()) js.time = d["time"].as<String>();
  if(d["reply"].is<const char*>()){
    String rep = d["reply"].as<String>();
    if(rep.length()) js.reply = rep;
  }

  // Known device proximity from PRIME BLE
  if(ev=="known_near" || ev=="known_far"){
    String mac = d["mac"]|"";
    String name= d["name"]|"";
    int rssi   = d["rssi"]|-100;
    if(mac.length()){
      int idx=findKnown(mac);
      if(idx<0 && name.length() && knownCount<KNOWN_MAX){
        addKnownDevice(mac,name,true);
        idx=knownCount-1;
      }
      if(idx>=0){
        bool wasNear=knownDevices[idx].nearby;
        knownDevices[idx].nearby=(ev=="known_near");
        knownDevices[idx].rssi=rssi;
        knownDevices[idx].lastSeen=millis()/1000;
        if(!wasNear && ev=="known_near"){
          addLog("NEAR: "+name, C_GOLD);
          tone(BUZZER,1000,80);
        }
      }
    }
  }

  // Handle AI reply
  if(ev=="ai_reply"){
    String rep = d["data"]|"";
    if(!rep.length()) rep = d["reply"]|"";
    if(rep.length()){
      addMind(rep, true);
      tone(BUZZER,660,60);
    }
  }
  // Chaos events
  else if(ev=="chaos_start"){ js.chaos=true;  tone(BUZZER,880,200); }
  else if(ev=="chaos_stop"){  js.chaos=false; tone(BUZZER,440,80); }
  // Deauth events
  else if(ev=="deauth_start"||ev=="deauth_tick"){
    js.console_online=true;
  }

  // Log event
  String logmsg="[MQTT]";
  if(ev.length()) logmsg+=" "+ev;
  String da=d["data"]|"";
  if(da.length()) logmsg+=" "+da;
  addLog(logmsg.substring(0,42), C_GOLD);
}

void consoleMqttReconnect(){
  if(WiFi.status()!=WL_CONNECTED) return;
  if(mqttClient.connected()) return;
  uint32_t now=millis();
  if(now-lastMqttRecon<8000) return;
  lastMqttRecon=now;
  if(mqttClient.connect(MQTT_CLIENT)){
    mqttClient.subscribe(MQTT_TOPIC_STATE);
    mqttClient.subscribe(MQTT_TOPIC_REPLY);
    mqttClient.subscribe(MQTT_TOPIC_EVENT);
    mqttClient.subscribe("jarvis/victims"); // قائمة ضحايا BLE من PRIME (v5)
    mqttClient.subscribe("jarvis/mood");    // sync المزاج (v5)
    addLog("MQTT v5 connected", C_GREEN);
    mqttRemoteMode = true;
  }
}

void consoleMqttLoop(){
  consoleMqttReconnect();
  if(mqttClient.connected()) mqttClient.loop();
}

// ─── JARVIS API ──────────────────────────────────────────────
void sendToPrimeMQTT(const String &cmd, const String &key="", const String &val=""){
  if(!mqttClient.connected()) return;
  JsonDocument d;
  d["cmd"]=cmd;
  if(key.length()&&val.length()) d[key]=val;
  String b; serializeJson(d,b);
  mqttClient.publish(MQTT_TOPIC_CMD, b.c_str());
}

void sendToPrime(const String &cmd, const String &key="", const String &val=""){
  if(WiFi.status()!=WL_CONNECTED) return;
  // MQTT mode (internet) — أو HTTP mode (local)
  if(mqttRemoteMode && mqttClient.connected()){
    sendToPrimeMQTT(cmd, key, val);
    return;
  }
  if(!cfgPrimeIP.length()) return;
  WiFiClient c; HTTPClient h; h.setTimeout(2000);
  h.begin(c,"http://"+cfgPrimeIP+"/api/console_cmd");
  h.addHeader("Content-Type","application/json");
  JsonDocument d;
  d["cmd"]=cmd;
  if(key.length()&&val.length()){d[key]=val;}
  String b; serializeJson(d,b);
  h.POST(b); h.end();
}

void sendAskAI(const String &prompt){
  if(WiFi.status()!=WL_CONNECTED) return;
  // Add to MIND tab as user message
  addMind(prompt, false);
  // MQTT mode
  if(mqttRemoteMode && mqttClient.connected()){
    JsonDocument d;
    d["cmd"]="ask_ai"; d["prompt"]=prompt;
    String b; serializeJson(d,b);
    mqttClient.publish(MQTT_TOPIC_CMD, b.c_str());
    return;
  }
  if(!cfgPrimeIP.length()) return;
  WiFiClient c; HTTPClient h; h.setTimeout(2000);
  h.begin(c,"http://"+cfgPrimeIP+"/api/console_cmd");
  h.addHeader("Content-Type","application/json");
  JsonDocument d;
  d["cmd"]="ask_ai"; d["prompt"]=prompt;
  String b; serializeJson(d,b);
  h.POST(b); h.end();
}

void fetchPrimeState(){
  if(!cfgPrimeIP.length()||WiFi.status()!=WL_CONNECTED) return;
  WiFiClient c; HTTPClient h; h.setTimeout(3000);
  if(!h.begin(c,"http://"+cfgPrimeIP+"/api/state")) return;
  int code=h.GET();
  if(code!=200){h.end();js.console_online=false;return;}
  String body=h.getString(); h.end();
  JsonDocument d;
  if(deserializeJson(d,body)) return;
  js.console_online=true;
  js.mood   = d["mood"]   | "normal";
  js.reply  = d["reply"]  | "";
  js.screen = d["screen"] | "";
  js.chaos  = d["chaos"]  | false;
  js.busy   = d["busy"]   | false;
  js.mem    = d["mem"]    | 0;
  js.time   = d["time"]   | "--:--";
  js.uptime = d["uptime"] | "0s";
  js.spamSent = d["stats"]["spamSent"] | 0;
  js.ssidRots = d["stats"]["ssidRots"] | 0;
  js.appleHits= d["stats"]["appleHits"]| 0;
  // Victims
  victimCount=0;
  JsonArray va=d["victims"];
  if(va){
    for(JsonObject v : va){
      if(victimCount>=VICTIM_MAX) break;
      victims[victimCount++]={
        v["name"]|"",v["addr"]|"",
        v["rssi"]|-99,(int)(v["type"]|0)
      };
    }
  }
  // WiFi
  wifiNetCount=0;
  JsonArray wa=d["wifi"];
  if(wa){
    for(JsonObject w : wa){
      if(wifiNetCount>=WIFI_MAX) break;
      wifiNets[wifiNetCount++]={
        w["ssid"]|"",w["rssi"]|-99,
        (uint8_t)(w["ch"]|0),(bool)(w["enc"]|false)
      };
    }
  }
}

// ─── JARVIS API endpoint (PUSH من JARVIS) ───────────────────
void handleJarvisMsg(){
  String body=server.arg("plain");
  JsonDocument d;
  if(!deserializeJson(d,body)){
    String ev=d["event"]|"event";
    String da=d["data"]|"";
    String mood=d["mood"]|"";
    bool chaos=d["chaos"]|false;

    // Update state
    if(mood.length()) js.mood=mood;
    js.chaos=chaos;
    js.console_online=true;
    // Log
    String logmsg="["+ev+"] "+da;
    uint16_t col=C_EYE;
    if(ev=="chaos_start"){col=C_RED; tone(BUZZER,880,200);}
    else if(ev=="chaos_stop"){col=C_GREEN; tone(BUZZER,440,80);}
    else if(ev=="ai_reply"){
      col=C_GOLD;
      // أضف رد الـ AI للـ MIND tab
      if(da.length()) addMind(da, true);
      // Switch to MIND tab if not there
      // (don't force switch — user might be doing something else)
    }
    else if(ev=="chaos_tick"){col=C_ORANGE;}
    else if(ev=="deauth_tick"){col=C_RED;}
    addLog(logmsg.substring(0,42),col);
  }
  server.send(200,"application/json","{\"ok\":true}");
}

// ─── AI Mind State ────────────────────────────────────────────
#define MIND_MSG_MAX 8
struct MindMsg { String text; bool fromJarvis; uint32_t ts; };
MindMsg mindMsgs[MIND_MSG_MAX];
int mindCount = 0;
String mindInput = "";
bool mindTyping = false;
int mindCursor = 0;

void addMind(const String &txt, bool fromJarvis){
  if(mindCount >= MIND_MSG_MAX){
    for(int i=1;i<MIND_MSG_MAX;i++) mindMsgs[i-1]=mindMsgs[i];
    mindCount--;
  }
  mindMsgs[mindCount++] = {txt, fromJarvis, millis()/1000};
}

// ─── Virtual Keyboard ────────────────────────────────────────
const char *AI_PROMPTS[]={
  "وضعك؟","نكتة","شعر","سر","تحفز","وقت","chaos"
};
#define AI_PROMPT_COUNT 7

// 3 layers: lowercase / uppercase / numbers+symbols
// كل سطر 10 حروف
const char *KB_LOWER[] = { "qwertyuiop","asdfghjkl","zxcvbnm   " };
const char *KB_UPPER[] = { "QWERTYUIOP","ASDFGHJKL","ZXCVBNM   " };
const char *KB_NUM[]   = { "1234567890","!@#$%^&*()","-=[]\\;',./" };
#define KB_ROWS_COUNT 3
#define KB_COLS_COUNT 10

// Keyboard state
bool  kbVisible  = false;
int   kbLayer    = 0;   // 0=lower 1=upper 2=num
// Key geometry (drawn over full content area when visible)
#define KB_Y      (TAB_H + 2)        // top of keyboard area
#define KB_KEY_W  30
#define KB_KEY_H  28
#define KB_ROW_Y0 (KB_Y)             // row 0 starts here
// Row x offsets (pixels) to centre each row
static const int KB_ROW_X[] = { 5, 20, 35 };

const char *kbRowPtr(int row){
  const char **rows = kbLayer==1?KB_UPPER : kbLayer==2?KB_NUM : KB_LOWER;
  return rows[row];
}

void drawKeyboard(){
  // Dark background
  spr.fillRect(0, KB_Y, SCR_W, SCR_H - KB_Y, 0x1082);

  // Input bar at top of keyboard
  spr.fillRect(0, KB_Y, SCR_W, 22, C_PANEL);
  spr.drawRect(0, KB_Y, SCR_W, 22, C_GOLD);
  spr.setTextColor(mindInput.length()?C_WHITE:C_DIM);
  spr.setTextSize(1);
  String disp = mindInput+"_";
  if(disp.length()>42) disp = disp.substring(disp.length()-42);
  spr.setCursor(4, KB_Y+7); spr.print(disp.c_str());

  // ⌫ icon
  spr.setTextColor(C_RED);
  spr.setCursor(SCR_W-18, KB_Y+7); spr.print("<");

  // Keys
  int ky = KB_Y + 24;
  for(int r=0;r<KB_ROWS_COUNT;r++){
    const char *row = kbRowPtr(r);
    int len = strlen(row);
    int rx = KB_ROW_X[r];
    for(int c=0;c<len;c++){
      char ch = row[c];
      int kx = rx + c*(KB_KEY_W+2);
      bool empty = (ch==' ');
      if(empty) continue;
      uint16_t bg = C_PANEL;
      uint16_t fg = C_WHITE;
      spr.fillRoundRect(kx, ky+r*(KB_KEY_H+3), KB_KEY_W, KB_KEY_H, 4, bg);
      spr.drawRoundRect(kx, ky+r*(KB_KEY_H+3), KB_KEY_W, KB_KEY_H, 4, C_DIM);
      spr.setTextColor(fg); spr.setTextSize(2);
      spr.setCursor(kx+8, ky+r*(KB_KEY_H+3)+6);
      spr.print(ch);
    }
  }

  // Bottom row: layer toggle | SPACE | SEND
  int botY = ky + KB_ROWS_COUNT*(KB_KEY_H+3) + 2;

  // [123] or [abc]
  spr.fillRoundRect(2, botY, 44, KB_KEY_H, 4, C_PANEL);
  spr.drawRoundRect(2, botY, 44, KB_KEY_H, 4, C_EYE);
  spr.setTextColor(C_EYE); spr.setTextSize(1);
  spr.setCursor(6, botY+10);
  spr.print(kbLayer==2?"abc":"123");

  // [SPACE]
  spr.fillRoundRect(50, botY, 160, KB_KEY_H, 4, C_PANEL);
  spr.drawRoundRect(50, botY, 160, KB_KEY_H, 4, C_DIM);
  spr.setTextColor(C_DIM); spr.setTextSize(1);
  spr.setCursor(110, botY+10); spr.print("SPACE");

  // [SEND]
  spr.fillRoundRect(214, botY, 102, KB_KEY_H, 4, C_GOLD);
  spr.setTextColor(C_BLACK); spr.setTextSize(1);
  spr.setCursor(240, botY+10); spr.print("SEND >");

  // [^] shift indicator
  spr.fillRoundRect(2, botY-32, 44, 26, 4, kbLayer==1?C_EYE:C_PANEL);
  spr.drawRoundRect(2, botY-32, 44, 26, 4, C_DIM);
  spr.setTextColor(kbLayer==1?C_BLACK:C_DIM); spr.setTextSize(1);
  spr.setCursor(14, botY-22); spr.print("SHF");
}

bool handleKbTouch(int tx, int ty){
  if(!kbVisible) return false;

  // Input bar backspace
  if(ty>=KB_Y && ty<KB_Y+22){
    if(tx>SCR_W-25){
      if(mindInput.length()) mindInput.remove(mindInput.length()-1);
    }
    return true;
  }

  int ky = KB_Y + 24;
  int botY = ky + KB_ROWS_COUNT*(KB_KEY_H+3) + 2;

  // Bottom row
  if(ty>=botY && ty<botY+KB_KEY_H){
    if(tx<48){           // [123/abc]
      kbLayer = (kbLayer==2)?0:2;
    } else if(tx<214){   // SPACE
      if(mindInput.length()<80) mindInput += " ";
    } else {             // SEND
      if(mindInput.length()){
        addMind(mindInput, false);
        sendAskAI(mindInput);
        mindInput="";
        kbVisible=false;
      }
    }
    return true;
  }

  // Shift row (above bottom row)
  if(ty>=botY-32 && ty<botY-6 && tx<48){
    kbLayer = (kbLayer==1)?0:1;
    return true;
  }

  // Key rows
  for(int r=0;r<KB_ROWS_COUNT;r++){
    int rowY = ky + r*(KB_KEY_H+3);
    if(ty>=rowY && ty<rowY+KB_KEY_H){
      int rx = KB_ROW_X[r];
      int col = (tx - rx) / (KB_KEY_W+2);
      if(col<0||col>=KB_COLS_COUNT) return true;
      const char *row = kbRowPtr(r);
      if(col>=(int)strlen(row)) return true;
      char ch = row[col];
      if(ch!=' ' && mindInput.length()<80){
        mindInput += ch;
        if(kbLayer==1) kbLayer=0; // auto back to lower after uppercase
        tone(BUZZER,1200,20);
      }
      return true;
    }
  }
  return true; // absorb any touch while kb visible
}

// ─── Draw functions ──────────────────────────────────────────
void drawTabs(){
  int tw = SCR_W/T_COUNT;
  for(int i=0;i<T_COUNT;i++){
    bool active=(i==curTab);
    uint16_t bg=active?TAB_COLORS[i]:C_PANEL;
    spr.fillRect(i*tw,0,tw,TAB_H,bg);
    spr.drawRect(i*tw,0,tw,TAB_H,active?TAB_COLORS[i]:C_DIM);
    spr.setTextColor(active?C_BLACK:C_DIM);
    spr.setTextSize(1);
    int tx=i*tw+tw/2-strlen(TAB_NAMES[i])*3;
    spr.setCursor(tx,TAB_H/2-4);
    spr.print(TAB_NAMES[i]);
  }
}

void drawStatusBar(){
  spr.fillRect(0,STATUS_Y,SCR_W,20,C_PANEL);
  spr.setTextSize(1);
  // Online indicator
  uint16_t cc=js.console_online?C_GREEN:C_RED;
  spr.fillCircle(8,STATUS_Y+10,4,cc);
  spr.setTextColor(js.console_online?C_GREEN:C_RED);
  spr.setCursor(16,STATUS_Y+6);
  spr.print(js.console_online?"PRIME online":"PRIME offline");
  // Time
  spr.setTextColor(C_DIM);
  spr.setCursor(SCR_W-80,STATUS_Y+6);
  spr.print(js.time);
  spr.print(" | ");
  spr.print(js.uptime);
  // Chaos
  if(js.chaos){
    spr.setTextColor(C_RED);
    spr.setCursor(140,STATUS_Y+6);
    spr.print("CHAOS!");
  }
}

void drawDash(){
  int y=CONTENT_Y+6;
  // مزاج JARVIS
  uint16_t mc=moodColor(js.mood);
  spr.fillRoundRect(4,y,120,52,8,C_PANEL);
  spr.drawRoundRect(4,y,120,52,8,mc);
  spr.setTextColor(mc);spr.setTextSize(2);
  spr.setCursor(14,y+6); spr.print("JARVIS");
  spr.setTextSize(1);spr.setTextColor(C_DIM);
  spr.setCursor(14,y+26); spr.print("Mood: ");
  spr.setTextColor(mc); spr.print(js.mood.c_str());
  spr.setCursor(90,y+26); spr.setTextSize(2);
  spr.setTextColor(mc); spr.print(moodEmoji(js.mood).c_str());
  spr.setTextSize(1);
  spr.setCursor(14,y+40);spr.setTextColor(C_DIM);
  spr.print("Mem:");spr.setTextColor(C_EYE);spr.print(js.mem);

  // Chaos panel
  spr.fillRoundRect(130,y,86,52,8,js.chaos?0x1a00:C_PANEL);
  spr.drawRoundRect(130,y,86,52,8,js.chaos?C_RED:C_DIM);
  spr.setTextColor(js.chaos?C_RED:C_DIM);spr.setTextSize(1);
  spr.setCursor(138,y+6); spr.print(js.chaos?"CHAOS ON":"CHAOS OFF");
  spr.setTextColor(C_YELLOW);spr.setCursor(138,y+20);
  spr.print("BT:"); spr.print(victimCount);
  spr.setTextColor(C_ORANGE);spr.setCursor(138,y+30);
  spr.print("SPAM:"); spr.print(js.spamSent);
  spr.setTextColor(C_DIM);spr.setCursor(138,y+40);
  spr.print("ROTS:");spr.print(js.ssidRots);

  // Busy indicator
  spr.fillRoundRect(222,y,94,52,8,C_PANEL);
  spr.drawRoundRect(222,y,94,52,8,C_DIM);
  spr.setTextColor(C_DIM);spr.setCursor(230,y+6);spr.print("Status");
  spr.setTextColor(js.busy?C_YELLOW:C_GREEN);
  spr.setCursor(230,y+18); spr.setTextSize(2);
  spr.print(js.busy?"busy":"ready");
  spr.setTextSize(1);spr.setCursor(230,y+40);
  spr.setTextColor(C_DIM);spr.print("WiFi:");
  spr.setTextColor(C_EYE);spr.print(wifiNetCount);

  y+=60;

  // آخر رسالة JARVIS
  spr.fillRoundRect(4,y,312,42,6,C_PANEL);
  spr.drawRoundRect(4,y,312,42,6,C_GOLD);
  spr.setTextColor(C_GOLD);spr.setCursor(10,y+4);spr.print("JARVIS says:");
  spr.setTextColor(C_WHITE);spr.setCursor(10,y+16);
  String rep=js.screen.length()?js.screen:(js.reply.length()?js.reply.substring(0,55):"...");
  if(rep.length()>55) rep=rep.substring(0,52)+"...";
  spr.print(rep.c_str());

  y+=50;

  // أزرار سريعة
  spr.setTextColor(C_DIM);spr.setCursor(4,y);spr.print("Quick:");
  y+=12;
  struct Q{const char *l;uint16_t c;};
  Q qs[]={{"CHAOS",C_RED},{"STOP",C_GREEN},{"SCAN",C_EYE},{"WAKEUP",C_GOLD}};
  for(int i=0;i<4;i++){
    int bx=4+i*78,by=y;
    spr.fillRoundRect(bx,by,74,22,5,C_PANEL);
    spr.drawRoundRect(bx,by,74,22,5,qs[i].c);
    spr.setTextColor(qs[i].c);
    int tx=bx+37-strlen(qs[i].l)*3;
    spr.setCursor(tx,by+7);spr.print(qs[i].l);
  }

  // Apple hits row
  y+=30;
  spr.setTextColor(C_DIM);spr.setCursor(4,y);
  spr.print("Apple:");spr.setTextColor(C_WHITE);spr.print(js.appleHits);
  spr.setTextColor(C_DIM);spr.setCursor(100,y);
  spr.print("WiFi nets:");spr.setTextColor(C_EYE);spr.print(wifiNetCount);
  spr.setTextColor(C_DIM);spr.setCursor(210,y);
  spr.print("BT victims:");spr.setTextColor(C_RED);spr.print(victimCount);
}

void drawBT(){
  if(victimCount==0){
    spr.setTextColor(C_DIM);spr.setTextSize(1);
    spr.setCursor(10,CONTENT_Y+60);
    spr.print("لا ضحايا — فعّل CHAOS MODE من JARVIS");
    return;
  }
  int y=CONTENT_Y+4;
  spr.setTextColor(C_EYE);spr.setTextSize(1);
  spr.setCursor(4,y);spr.print("BT Victims: ");spr.print(victimCount);
  y+=14;
  int shown=min(victimCount,12);
  for(int i=0;i<shown;i++){
    bool alt=i%2==0;
    spr.fillRect(0,y,SCR_W,16,alt?C_PANEL:C_BG);
    // Icon
    spr.setTextColor(typeColor(victims[i].type));
    spr.setCursor(2,y+4);spr.print(typeIcon(victims[i].type));
    // Name
    spr.setTextColor(C_WHITE);
    String n=victims[i].name.length()?victims[i].name:victims[i].addr.substring(0,12);
    if(n.length()>18) n=n.substring(0,15)+"..";
    spr.setCursor(26,y+4);spr.print(n.c_str());
    // RSSI bar
    drawSigBar(220,y+4,victims[i].rssi,55,8);
    // dBm
    spr.setTextColor(C_DIM);
    spr.setCursor(278,y+4);spr.print(victims[i].rssi);
    y+=16;
    if(y>STATUS_Y-10) break;
  }
  // Known Devices panel
  if(knownCount>0 && y<=STATUS_Y-20){
    spr.fillRect(0,y,SCR_W,14,C_PANEL);
    spr.setTextColor(C_GOLD);spr.setTextSize(1);
    spr.setCursor(2,y+3);spr.print("Known:");
    int dx=50;
    for(int i=0;i<knownCount&&dx<SCR_W-20;i++){
      uint16_t nc=knownDevices[i].nearby?C_GREEN:C_DIM;
      spr.setTextColor(nc);
      spr.setCursor(dx,y+3);
      spr.print(knownDevices[i].name.c_str());
      spr.setTextColor(nc);
      spr.setCursor(dx+knownDevices[i].name.length()*6+2,y+3);
      spr.print(knownDevices[i].nearby?"●":"○");
      dx+=knownDevices[i].name.length()*6+16;
    }
  }
}

// ─── Deauth State (للتعاون CONSOLE↔PRIME) ────────────────────
int selectedWifi = -1;      // شبكة WiFi محددة للـ deauth
bool deauthActive = false;  // هل الـ deauth شغال من CONSOLE

void sendDeauthCmd(int idx){
  if(idx<0||idx>=wifiNetCount) return;
  // نحتاج BSSID — نطلب من PRIME عبر ask_ai أو نستخدم scan results
  // هنا نرسل أمر deauth_start مع channel فقط (BSSID من PRIME)
  String cmd = "{\"cmd\":\"deauth_start\",\"bssid\":\"FF:FF:FF:FF:FF:FF\",\"ch\":" + String(wifiNets[idx].ch) + "}";
  WiFiClient c; HTTPClient h;
  h.begin(c,"http://"+cfgPrimeIP+"/api/console_cmd");
  h.addHeader("Content-Type","application/json");
  h.POST(cmd); h.end();
  deauthActive = true;
  selectedWifi = idx;
  addLog("DEAUTH ch"+String(wifiNets[idx].ch)+": "+wifiNets[idx].ssid.substring(0,12), C_RED);
}

void drawWifi(){
  if(wifiNetCount==0){
    spr.setTextColor(C_DIM);spr.setTextSize(1);
    spr.setCursor(10,CONTENT_Y+60);
    spr.print("اضغط CMD > WiFi Scan");
    return;
  }
  int y=CONTENT_Y+4;
  // Header مع زر stop deauth
  if(deauthActive){
    spr.fillRect(SCR_W-70,y,70,12,C_RED);
    spr.setTextColor(C_WHITE);spr.setTextSize(1);
    spr.setCursor(SCR_W-66,y+2);spr.print("DEAUTH STOP");
  }
  spr.setTextColor(C_GREEN);spr.setTextSize(1);
  spr.setCursor(4,y);spr.print("WiFi: ");spr.print(wifiNetCount);
  if(deauthActive){spr.setTextColor(C_RED);spr.print(" [DEAUTH ON]");}
  y+=14;
  int shown=min(wifiNetCount,12);
  for(int i=0;i<shown;i++){
    bool alt=i%2==0;
    bool sel=(i==selectedWifi&&deauthActive);
    spr.fillRect(0,y,SCR_W,15,sel?0x6000:alt?C_PANEL:C_BG);
    // Lock
    spr.setTextColor(wifiNets[i].enc?C_YELLOW:C_GREEN);
    spr.setCursor(2,y+3);spr.print(wifiNets[i].enc?"L":"O");
    // SSID
    spr.setTextColor(sel?C_RED:C_WHITE);
    String s=wifiNets[i].ssid.length()?wifiNets[i].ssid:"(hidden)";
    if(s.length()>22) s=s.substring(0,19)+"..";
    spr.setCursor(16,y+3);spr.print(s.c_str());
    // Ch
    spr.setTextColor(C_DIM);
    spr.setCursor(214,y+3);spr.print("c");spr.print(wifiNets[i].ch);
    // Bar
    drawSigBar(252,y+3,wifiNets[i].rssi,40,8);
    y+=15;
    if(y>STATUS_Y-10) break;
  }
  // أجهزة مكتشفة على الشبكة
  if(netDevCount>0){
    int ny=STATUS_Y-18;
    spr.fillRect(0,ny,SCR_W,18,C_PANEL);
    spr.setTextColor(C_EYE);spr.setTextSize(1);
    spr.setCursor(2,ny+5);
    spr.print("Found:");
    int dx=46;
    for(int i=0;i<min(netDevCount,4);i++){
      uint16_t nc=netDevices[i].isPrime?C_GOLD:C_DIM;
      spr.setTextColor(nc);
      spr.setCursor(dx,ny+5);
      String label=netDevices[i].isPrime?"PRIME":netDevices[i].ip.substring(netDevices[i].ip.lastIndexOf('.')+1);
      spr.print(label.c_str());
      dx+=label.length()*6+8;
    }
  } else {
    // زر مسح الشبكة
    spr.fillRect(0,STATUS_Y-18,SCR_W,18,C_PANEL);
    spr.drawRect(0,STATUS_Y-18,SCR_W,18,C_DIM);
    spr.setTextColor(netScanBusy?C_YELLOW:C_EYE);spr.setTextSize(1);
    spr.setCursor(4,STATUS_Y-12);
    spr.print(netScanBusy?"Scanning network...":"[Scan Network] touch here");
  }

  // تلميح
  spr.setTextColor(C_TEAL);spr.setTextSize(1);
  spr.setCursor(2,STATUS_Y-30);
  spr.print(deauthActive?"Touch: stop deauth":"Touch network: DEAUTH");
}

void drawCmd(){
  int y=CONTENT_Y+4;
  // Control buttons
  struct Btn{const char *l;uint16_t c;};
  Btn btns[]={
    {"CHAOS ON",C_RED},{"CHAOS OFF",C_GREEN},
    {"WiFi Scan",C_EYE},{"BT Scan",C_YELLOW},
    {"Mood:Happy",C_GREEN},{"Mood:Angry",C_RED},
    {"Wake Up",C_GOLD},{"Clear Mem",C_PURPLE}
  };
  for(int i=0;i<8;i++){
    int col=i%2, row=i/2;
    int bx=4+col*156, by=y+row*30;
    spr.fillRoundRect(bx,by,150,26,6,C_PANEL);
    spr.drawRoundRect(bx,by,150,26,6,btns[i].c);
    spr.setTextColor(btns[i].c);spr.setTextSize(1);
    int tx=bx+75-strlen(btns[i].l)*3;
    spr.setCursor(tx,by+9);spr.print(btns[i].l);
  }
  y+=130;

  // SPAM selector
  spr.setTextColor(C_DIM);spr.setCursor(4,y);spr.print("BLE SPAM:");
  const char *st[]={"Apple","Android","Windows","ALL"};
  for(int i=0;i<4;i++){
    int bx=4+i*78;
    spr.fillRoundRect(bx,y+10,74,20,5,C_PANEL);
    spr.drawRoundRect(bx,y+10,74,20,5,C_ORANGE);
    spr.setTextColor(C_ORANGE);
    int tx=bx+37-strlen(st[i])*3;
    spr.setCursor(tx,y+15);spr.print(st[i]);
  }
  y+=36;

  // AI Quick prompts
  spr.setTextColor(C_DIM);spr.setCursor(4,y);spr.print("Ask AI:");
  y+=12;
  for(int i=0;i<AI_PROMPT_COUNT;i++){
    int bx=4+(i%4)*78, by=y+(i/4)*22;
    spr.fillRoundRect(bx,by,74,18,4,C_PANEL);
    spr.drawRoundRect(bx,by,74,18,4,C_EYE);
    spr.setTextColor(C_EYE);
    int tx=bx+37-strlen(AI_PROMPTS[i])*3;
    spr.setCursor(tx,by+5);spr.print(AI_PROMPTS[i]);
  }
}

void drawLogs(){
  int y=CONTENT_Y+2;
  spr.setTextColor(C_PURPLE);spr.setTextSize(1);
  spr.setCursor(4,y);spr.print("Event Log  ");
  spr.setTextColor(C_DIM);spr.print(logCount);spr.print(" events");
  y+=14;
  int start=max(0,logCount-7+logScroll);
  if(start>=logCount) start=max(0,logCount-7);
  for(int i=start;i<logCount&&y<STATUS_Y-4;i++){
    bool alt=(i%2==0);
    spr.fillRect(0,y,SCR_W,14,alt?C_PANEL:C_BG);
    // Timestamp
    spr.setTextColor(C_DIM);
    uint32_t sec=logs[i].ts;
    uint32_t m=sec/60,s=sec%60;
    char ts[8]; snprintf(ts,8,"%02d:%02d ",(int)(m%60),(int)s);
    spr.setCursor(2,y+2);spr.print(ts);
    // Message
    spr.setTextColor(logs[i].col);
    spr.setCursor(42,y+2);spr.print(logs[i].msg.c_str());
    y+=14;
  }
  if(!logCount){
    spr.setTextColor(C_DIM);spr.setCursor(4,y+30);
    spr.print("لا أحداث بعد — جارفس لازم يكون متصل");
  }
  // Scroll hint
  if(logCount>7){
    spr.setTextColor(C_DIM);spr.setCursor(SCR_W-50,CONTENT_Y+2);
    spr.print("SCROLL:");spr.print(logScroll);
  }
}

// ─── Draw MIND (AI Brain tab) ─────────────────────────────────
void drawMind(){
  // لو keyboard مفتوح ارسم الـ keyboard بس
  if(kbVisible){ drawKeyboard(); return; }

  int y = CONTENT_Y + 2;
  // Header
  spr.fillRect(0,y,SCR_W,14,C_PANEL);
  spr.setTextColor(C_GOLD); spr.setTextSize(1);
  spr.setCursor(4,y+3); spr.print("JARVIS MIND");
  spr.setTextColor(js.busy?C_YELLOW:C_EYE);
  spr.setCursor(SCR_W-50,y+3); spr.print(js.busy?"thinking...":"ready");
  // MQTT status
  spr.setTextColor(mqttClient.connected()?C_GREEN:C_DIM);
  spr.setCursor(SCR_W-100,y+3);
  spr.print(mqttClient.connected()?"[MQTT]":"[HTTP]");
  y += 16;

  // Chat messages area
  int chatH = CONTENT_H - 60; // reserve bottom for input+prompts
  int msgH  = 18;
  int start = max(0, mindCount - chatH/msgH);
  for(int i=start; i<mindCount && y < CONTENT_Y+chatH; i++){
    bool jv = mindMsgs[i].fromJarvis;
    uint16_t bg  = jv ? 0x0821 : 0x0404;
    uint16_t col = jv ? C_EYE  : C_WHITE;
    spr.fillRect(0,y,SCR_W,msgH,bg);
    spr.setTextColor(jv?C_EYE:C_DIM);
    spr.setCursor(2,y+5); spr.print(jv?"J:":"U:");
    spr.setTextColor(col);
    String txt = mindMsgs[i].text;
    if(txt.length()>44) txt = txt.substring(0,41)+"...";
    spr.setCursor(16,y+5); spr.print(txt.c_str());
    y += msgH;
  }
  if(!mindCount){
    spr.setTextColor(C_DIM); spr.setTextSize(1);
    spr.setCursor(10,CONTENT_Y+50);
    spr.print("Touch input bar to type");
    spr.setCursor(10,CONTENT_Y+65);
    spr.print("or tap a quick prompt");
  }

  // Input box — tap to open keyboard
  int iy = STATUS_Y - 60;
  spr.fillRect(0,iy,SCR_W,22,C_PANEL);
  spr.drawRect(0,iy,SCR_W,22,C_GOLD);
  spr.setTextColor(mindInput.length()?C_WHITE:C_DIM);
  String disp = mindInput.length()? mindInput+"_" : "[ tap to type ]";
  if(disp.length()>40) disp=disp.substring(disp.length()-40);
  spr.setCursor(4,iy+7); spr.print(disp.c_str());
  // keyboard icon
  spr.setTextColor(C_EYE);
  spr.setCursor(SCR_W-20,iy+7); spr.print("KB");

  // Quick prompt buttons (2 rows, 4 cols)
  int by = iy + 24;
  for(int i=0;i<AI_PROMPT_COUNT&&i<8;i++){
    int bx = 4 + (i%4)*78;
    int byi = by + (i/4)*18;
    spr.fillRoundRect(bx,byi,74,16,4,C_PANEL);
    spr.drawRoundRect(bx,byi,74,16,4,C_GOLD);
    spr.setTextColor(C_GOLD); spr.setTextSize(1);
    int tw2 = strlen(AI_PROMPTS[i])*6;
    spr.setCursor(bx+(74-tw2)/2,byi+4); spr.print(AI_PROMPTS[i]);
  }
}

// ─── Render ──────────────────────────────────────────────────
uint32_t lastFrame=0;
void render(){
  spr.fillSprite(C_BG);
  drawTabs();
  switch(curTab){
    case T_DASH: drawDash(); break;
    case T_BT:   drawBT();   break;
    case T_WIFI: drawWifi(); break;
    case T_CMD:  drawCmd();  break;
    case T_LOGS: drawLogs(); break;
    case T_MIND: drawMind(); break;
    default: break;
  }
  drawStatusBar();
  spr.pushSprite(0,0);
}

// ─── Touch Handler ───────────────────────────────────────────
void handleTouch(int tx, int ty){
  // Tabs
  if(ty<TAB_H){
    int tw=SCR_W/T_COUNT;
    int t=tx/tw;
    if(t>=0&&t<T_COUNT){ curTab=(Tab)t; kbVisible=false; }
    return;
  }

  // Per-tab touch
  switch(curTab){
    case T_DASH: {
      // Quick buttons row
      int qy=CONTENT_Y+6+60+50+12;
      if(ty>=qy&&ty<qy+22){
        int col=(tx-4)/78;
        if(col==0) sendToPrime("chaos_on");
        else if(col==1) sendToPrime("chaos_off");
        else if(col==2) sendToPrime("wifi_scan");
        else if(col==3) sendAskAI("صحى يا جارفس وقل هلا!");
        addLog(col==0?"CHAOS ON sent":col==1?"CHAOS OFF sent":col==2?"WiFi Scan sent":"WAKEUP sent",C_ORANGE);
      }
      break;
    }
    case T_CMD: {
      int y=CONTENT_Y+4;
      // Main buttons (8 buttons, 2 cols, 4 rows)
      if(ty>=y&&ty<y+120){
        int row=(ty-y)/30, col=(tx-4)/156;
        int idx=row*2+col;
        const char *cmds[]={"chaos_on","chaos_off","wifi_scan","bt_scan","mood","mood","ask_ai","clear_mem"};
        if(idx>=0&&idx<8){
          if(idx==4) sendToPrime("mood","mood","happy");
          else if(idx==5) sendToPrime("mood","mood","angry");
          else if(idx==6) sendAskAI("صحى يا جارفس وقل هلا بشكل درامي!");
          else if(idx==7){sendToPrime("ask_ai","prompt","امسح ذاكرتك بالعراقي");}
          else sendToPrime(cmds[idx]);
          addLog(String("CMD: ")+cmds[idx],C_ORANGE);
        }
      }
      // SPAM selector
      int sy=y+140;
      if(ty>=sy&&ty<sy+30){
        int t=(tx-4)/78;
        if(t>=0&&t<4){
          JsonDocument d; d["cmd"]="spam_type"; d["spam_type"]=t;
          WiFiClient c; HTTPClient h; h.setTimeout(1500);
          h.begin(c,"http://"+cfgPrimeIP+"/api/spam_type?t="+String(t));
          h.GET(); h.end();
          const char *sn[]={"Apple","Android","Windows","ALL"};
          addLog(String("SPAM: ")+sn[t],C_ORANGE);
        }
      }
      // AI prompts
      int ay=y+176;
      if(ty>=ay&&ty<ay+44){
        int col=(tx-4)/78, row=(ty-ay)/22;
        int idx=row*4+col;
        if(idx>=0&&idx<AI_PROMPT_COUNT){
          sendAskAI(AI_PROMPTS[idx]);
          addLog(String("AI: ")+AI_PROMPTS[idx],C_GOLD);
        }
      }
      break;
    }
    case T_WIFI: {
      int y=CONTENT_Y+4+14;
      // Network scan button (bottom bar)
      if(ty>=STATUS_Y-18 && !netScanBusy){
        // tap on a discovered device → set as PRIME IP
        if(netDevCount>0){
          int dx=46;
          for(int i=0;i<min(netDevCount,4);i++){
            String label=netDevices[i].isPrime?"PRIME":netDevices[i].ip.substring(netDevices[i].ip.lastIndexOf('.')+1);
            int dw=label.length()*6+8;
            if(tx>=dx && tx<dx+dw){
              cfgPrimeIP=netDevices[i].ip;
              prefs.putString("prime_ip",cfgPrimeIP);
              addLog("PRIME set: "+cfgPrimeIP, C_GOLD);
              break;
            }
            dx+=dw;
          }
        } else {
          // ابدأ مسح الشبكة في background
          addLog("Network scan...",C_EYE);
          netScanPing();
          addLog(String("Found ")+netDevCount+" devices",C_GREEN);
        }
        break;
      }
      // Stop deauth button
      if(deauthActive && ty<CONTENT_Y+4+12 && tx>SCR_W-70){
        sendToPrime("deauth_stop");
        deauthActive=false; selectedWifi=-1;
        addLog("DEAUTH stopped",C_YELLOW);
        break;
      }
      // Touch on network row = select for deauth
      int row=(ty-y)/15;
      if(row>=0&&row<min(wifiNetCount,12)){
        if(deauthActive && selectedWifi==row){
          sendToPrime("deauth_stop");
          deauthActive=false; selectedWifi=-1;
          addLog("DEAUTH stopped",C_YELLOW);
        } else {
          sendDeauthCmd(row);
        }
      }
      break;
    }
    case T_LOGS: {
      // Scroll logs
      int midX=SCR_W/2;
      if(tx<midX) logScroll=max(0,logScroll-1);
      else logScroll=min(max(0,logCount-7),logScroll+1);
      break;
    }
    case T_MIND: {
      // لو keyboard مفتوح وجّه اللمس له
      if(kbVisible){
        handleKbTouch(tx,ty);
        break;
      }
      int iy = STATUS_Y - 60;
      // Input bar → افتح keyboard
      if(ty >= iy && ty < iy+22){
        kbVisible = true;
        kbLayer   = 0;
        break;
      }
      // Quick AI prompts
      int by = iy + 24;
      if(ty >= by && ty < by + 36){
        int col2 = (tx-4)/78;
        int row2 = (ty-by)/18;
        int idx = row2*4+col2;
        if(idx>=0 && idx<AI_PROMPT_COUNT){
          addMind(AI_PROMPTS[idx], false);
          sendAskAI(AI_PROMPTS[idx]);
          addLog(String("AI: ")+AI_PROMPTS[idx], C_GOLD);
        }
      }
      break;
    }
    default: break;
  }
}

// ─── Boot screen ─────────────────────────────────────────────
void bootScreen(){
  tft.fillScreen(TFT_BLACK);
  tft.setTextColor(TFT_CYAN);tft.setTextSize(3);
  tft.setCursor(40,80);tft.print("JARVIS");
  tft.setTextSize(2);tft.setCursor(60,120);tft.print("CONSOLE v2.0");
  tft.setTextSize(1);tft.setTextColor(TFT_DARKGREY);
  tft.setCursor(80,165);tft.print("HOME BASE UNIT");
  delay(1200);
}

// ─── Setup ───────────────────────────────────────────────────
void setup(){
  Serial.begin(115200);

  // Backlight
  pinMode(TFT_BL, OUTPUT);
  digitalWrite(TFT_BL, HIGH);

  // Buzzer
  pinMode(BUZZER, OUTPUT);
  digitalWrite(BUZZER, LOW);

  // Touch
  pinMode(TOUCH_CS, OUTPUT);
  digitalWrite(TOUCH_CS, HIGH);
  pinMode(TOUCH_IRQ, INPUT);

  tft.init();
  tft.setRotation(1);
  tft.fillScreen(TFT_BLACK);

  spr.createSprite(SCR_W, SCR_H);
  spr.setTextWrap(false);

  bootScreen();

  prefs.begin("console", false);
  cfgSsid    = prefs.getString("ssid","");
  cfgPass    = prefs.getString("pass","");
  cfgPrimeIP = prefs.getString("prime_ip","");

  // Routes
  server.on("/api/jarvis", HTTP_POST, handleJarvisMsg);
  server.on("/api/state", HTTP_GET, [](){
    JsonDocument d;
    d["online"]=true; d["tab"]=(int)curTab; d["logs"]=logCount;
    String o; serializeJson(d,o);
    server.send(200,"application/json",o);
  });
  server.on("/", HTTP_GET, [](){
    if(!cfgSsid.length()||WiFi.status()!=WL_CONNECTED){
      startAP(); return;
    }
    server.send(200,"text/plain","CONSOLE online. Use JARVIS PRIME UI.");
  });
  server.on("/setup", HTTP_GET, [](){
    // force setup page
    String h="<meta charset='utf-8'><form method='POST' action='/save'>";
    h+="<input name='ssid' placeholder='WiFi' value='"+cfgSsid+"'>";
    h+="<input name='pass' type='password' placeholder='Pass'>";
    h+="<input name='prime_ip' placeholder='PRIME IP' value='"+cfgPrimeIP+"'>";
    h+="<button>Save</button></form>";
    server.send(200,"text/html",h);
  });
  server.on("/save", HTTP_POST, [](){
    String s=server.arg("ssid"),p=server.arg("pass"),ip=server.arg("prime_ip");
    if(s.length()) prefs.putString("ssid",s);
    if(p.length()) prefs.putString("pass",p);
    if(ip.length()) prefs.putString("prime_ip",ip);
    server.send(200,"text/plain","Saved. Restarting...");
    delay(800); ESP.restart();
  });

  if(cfgSsid.length()){
    tft.setTextColor(TFT_DARKGREY);tft.setTextSize(1);
    tft.setCursor(10,195);tft.print("Connecting to ");tft.print(cfgSsid);
    WiFi.mode(WIFI_STA); WiFi.begin(cfgSsid.c_str(),cfgPass.c_str());
    uint32_t t0=millis();
    while(WiFi.status()!=WL_CONNECTED&&millis()-t0<15000) delay(100);
    if(WiFi.status()==WL_CONNECTED){
      tft.setTextColor(TFT_GREEN);tft.setCursor(10,205);
      tft.print("Connected: ");tft.print(WiFi.localIP());
      addLog("WiFi OK: "+WiFi.localIP().toString(),C_GREEN);
    } else {
      addLog("WiFi FAILED — AP mode",C_RED);
      startAP();
    }
  } else {
    startAP();
  }

  server.begin();
  addLog("CONSOLE v2.0 booted!",C_GOLD);
  if(cfgPrimeIP.length()) addLog("PRIME: "+cfgPrimeIP,C_EYE);

  // Known devices (أضف MAC أجهزتك هنا)
  // addKnownDevice("AA:BB:CC:DD:EE:FF","My Phone",true);
  // PRIME يضيف نفسه تلقائياً عبر MQTT state

  // MQTT setup
  mqttClient.setServer(MQTT_HOST, MQTT_PORT);
  mqttClient.setCallback(consoleMqttCallback);
  mqttClient.setKeepAlive(30);
  mqttClient.setBufferSize(512);
  if(WiFi.status()==WL_CONNECTED){
    addLog("MQTT connecting...",C_GOLD);
    consoleMqttReconnect();
  }

  // Boot tone
  tone(BUZZER, 440, 100); delay(120);
  tone(BUZZER, 660, 80);  delay(100);
  tone(BUZZER, 880, 60);
}

// ─── Loop ─────────────────────────────────────────────────────
uint32_t lastFetch = 0;
uint32_t lastTouchT = 0;

void loop(){
  server.handleClient();
  consoleMqttLoop();
  startBleScan(); // BLE proximity scan background

  // Fetch PRIME state كل 3 ثواني (HTTP فقط لو مو MQTT mode)
  uint32_t now=millis();
  if(now-lastFetch>3000){
    lastFetch=now;
    if(!mqttRemoteMode || !mqttClient.connected()){
      fetchPrimeState();
    }
  }

  // Touch
  if(now-lastTouchT>80){
    lastTouchT=now;
    TPoint t=readTouch();
    if(t.pressed&&!touchHandled){
      touchHandled=true;
      handleTouch(t.x,t.y);
    } else if(!t.pressed){
      touchHandled=false;
    }
  }

  // Render
  if(now-lastFrame>=40){
    lastFrame=now;
    render();
  }
}
