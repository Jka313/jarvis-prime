/*
  ================================================================
   J.A.R.V.I.S  CONSOLE  v1.0
   CYD (Cheap Yellow Display) — ESP32 + ILI9341 2.4" 320×240
   XPT2046 Touch
  ================================================================
   هذا الجهاز هو CONSOLE — شريك JARVIS PRIME (T-Display)
   - يعرض ما يقوله JARVIS على شاشة كبيرة
   - يعرض ضحايا البلوتوث والشبكات
   - يستقبل أوامر JARVIS ويرسل أوامر إليه
   - يتصل بـ JARVIS عبر WiFi
   ================================================================
   CYD Pin Mapping (الأكثر شيوعاً):
   TFT: SCK=14, MOSI=13, MISO=12, CS=15, DC=2, RST=-1, BL=21
   Touch: SCK=14, MOSI=13, MISO=12, CS=33, IRQ=36
  ================================================================
*/

#include <WiFi.h>
#include <WebServer.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <SPI.h>

// ─── TFT Display ─────────────────────────────────────────────
#include <TFT_eSPI.h>  // ستحتاج User_Setup.h للـ CYD
TFT_eSPI tft = TFT_eSPI();
TFT_eSprite spr = TFT_eSprite(&tft); // double buffer

// ─── Colors (RGB565) ─────────────────────────────────────────
#define C_BG      0x0000
#define C_EYE     0x07FF
#define C_WHITE   0xFFFF
#define C_DIM     0x52AA
#define C_ACC     0xFD20
#define C_GREEN   0x07E0
#define C_RED     0xF800
#define C_YELLOW  0xFFE0
#define C_ORANGE  0xFC00
#define C_CYAN    0x07FF
#define C_PURPLE  0x780F

#define SCR_W 320
#define SCR_H 240

// ─── Settings ────────────────────────────────────────────────
Preferences prefs;
String cfgSsid, cfgPass, cfgPrimeIP;
bool cfgPrimeIPStored = false;

// ─── Network ─────────────────────────────────────────────────
WebServer server(80);
bool apMode = false;
bool primeConnected = false;
uint32_t lastPrimePing = 0;
uint32_t lastPrimeFetch = 0;

// ─── JARVIS State ─────────────────────────────────────────────
struct JarvisState {
  String mood = "normal";
  String reply = "في انتظار JARVIS...";
  String screen = "";
  bool chaos = false;
  int victims = 0;
  String event = "";
  String data = "";
  String time = "--:--";
  bool busy = false;
};
JarvisState jarvis;

// ─── WiFi Victims (من JARVIS) ────────────────────────────────
struct BtVictim { String name; String addr; int rssi; };
#define VICTIM_MAX 20
BtVictim victims[VICTIM_MAX];
int victimCount = 0;

struct WifiNet { String ssid; int rssi; uint8_t ch; bool enc; };
#define WIFI_MAX 15
WifiNet wifiNets[WIFI_MAX];
int wifiNetCount = 0;

// ─── UI State ─────────────────────────────────────────────────
enum Screen { S_MAIN, S_VICTIMS, S_WIFI, S_CMD };
Screen currentScreen = S_MAIN;
uint32_t lastRender = 0;
uint32_t msgUntil = 0;
String msgText = "";

// ─── Touch ───────────────────────────────────────────────────
#define TOUCH_CS 33
#define TOUCH_IRQ 36
bool touchDown = false;
uint32_t touchT0 = 0;

bool getTouchXY(int &tx, int &ty){
  if(digitalRead(TOUCH_IRQ) == HIGH) return false;
  // Simple XPT2046 read
  SPI.beginTransaction(SPISettings(1000000, MSBFIRST, SPI_MODE0));
  digitalWrite(TOUCH_CS, LOW);
  SPI.transfer(0xD0); // X
  int x = (SPI.transfer(0) << 8 | SPI.transfer(0)) >> 3;
  SPI.transfer(0x90); // Y
  int y = (SPI.transfer(0) << 8 | SPI.transfer(0)) >> 3;
  digitalWrite(TOUCH_CS, HIGH);
  SPI.endTransaction();
  // Map to screen
  tx = map(x, 300, 3800, 0, SCR_W);
  ty = map(y, 300, 3800, 0, SCR_H);
  tx = constrain(tx, 0, SCR_W-1);
  ty = constrain(ty, 0, SCR_H-1);
  return true;
}

// ─── Send command to JARVIS ───────────────────────────────────
bool sendToPrime(const String &cmd, const String &extra="", const String &extraVal=""){
  if(!cfgPrimeIP.length()||WiFi.status()!=WL_CONNECTED) return false;
  WiFiClient c; HTTPClient h;
  h.setTimeout(1500);
  h.begin(c,"http://"+cfgPrimeIP+"/api/console_cmd");
  h.addHeader("Content-Type","application/json");
  JsonDocument d;
  d["cmd"]=cmd;
  if(extra.length()) d[extra]=extraVal;
  String b; serializeJson(d,b);
  int code=h.POST(b); h.end();
  return code==200;
}

// ─── Fetch JARVIS state ───────────────────────────────────────
void fetchPrimeState(){
  if(!cfgPrimeIP.length()||WiFi.status()!=WL_CONNECTED) return;
  WiFiClient c; HTTPClient h;
  h.setTimeout(2000);
  h.begin(c,"http://"+cfgPrimeIP+"/api/state");
  int code=h.GET();
  if(code==200){
    String body=h.getString();
    JsonDocument d;
    if(!deserializeJson(d,body)){
      primeConnected=true;
      lastPrimePing=millis();
      jarvis.mood=d["mood"]|"normal";
      jarvis.reply=d["reply"]|"";
      jarvis.chaos=d["chaos"]|false;
      jarvis.busy=d["busy"]|false;
      jarvis.time=d["time"]|"--:--";
      // victims
      victimCount=0;
      for(auto v:d["victims"].as<JsonArray>()){
        if(victimCount<VICTIM_MAX){
          victims[victimCount++]={v["name"]|"",v["addr"]|"",v["rssi"]|-99};
        }
      }
      // wifi
      wifiNetCount=0;
      for(auto w:d["wifi"].as<JsonArray>()){
        if(wifiNetCount<WIFI_MAX){
          wifiNets[wifiNetCount++]={w["ssid"]|"",w["rssi"]|-99,(uint8_t)(int)w["ch"],w["enc"]|true};
        }
      }
    }
  } else {
    if(millis()-lastPrimePing>10000) primeConnected=false;
  }
  h.end();
}

// ─── JARVIS inbound messages ──────────────────────────────────
void handleJarvisMsg(){
  String body=server.arg("plain");
  JsonDocument d;
  if(!deserializeJson(d,body)){
    jarvis.event=d["event"]|"";
    jarvis.data=d["data"]|"";
    if(d.containsKey("mood")) jarvis.mood=d["mood"]|"normal";
    if(d.containsKey("chaos")) jarvis.chaos=d["chaos"]|false;
    if(d.containsKey("victims")) jarvis.victims=d["victims"]|0;
    msgText=jarvis.event+": "+jarvis.data;
    msgUntil=millis()+6000;
  }
  server.send(200,"application/json","{\"ok\":true}");
}

// ─── Helpers ──────────────────────────────────────────────────
uint16_t moodColor(const String &m){
  if(m=="chaos") return C_RED;
  if(m=="happy") return C_GREEN;
  if(m=="angry") return C_RED;
  if(m=="love") return C_PURPLE;
  if(m=="sad") return C_CYAN;
  if(m=="surprised") return C_YELLOW;
  if(m=="sleepy") return C_DIM;
  return C_EYE;
}

String moodEmoji(const String &m){
  if(m=="chaos") return "CHAOS";
  if(m=="happy") return "HAPPY";
  if(m=="angry") return "ANGRY";
  if(m=="love") return "LOVE";
  if(m=="sad") return "SAD";
  if(m=="surprised") return "WOW";
  if(m=="sleepy") return "ZZZ";
  return "OK";
}

// ─── Drawing ──────────────────────────────────────────────────
void drawStatusBar(){
  spr.fillRect(0, 0, SCR_W, 20, jarvis.chaos ? C_RED : 0x0821);
  spr.setTextSize(1); spr.setTextColor(C_WHITE);
  spr.setCursor(4,6);
  spr.print("JARVIS CONSOLE | ");
  spr.print(jarvis.time);
  // PRIME connection indicator
  uint16_t pc = primeConnected ? C_GREEN : C_RED;
  spr.fillCircle(SCR_W-8, 10, 5, pc);
  if(jarvis.chaos){
    if((millis()/400)%2){ spr.fillRect(0,0,SCR_W,20,C_RED); spr.setTextColor(C_WHITE); spr.setCursor(4,6); }
    spr.print(">> CHAOS MODE << VICTIMS: "); spr.print(victimCount);
  }
}

void drawTabBar(){
  const char *tabs[]={"MAIN","BT SCAN","WiFi","CMD"};
  int tw=SCR_W/4;
  for(int i=0;i<4;i++){
    uint16_t bg=(i==(int)currentScreen)?C_EYE:0x1082;
    uint16_t fg=(i==(int)currentScreen)?C_BG:C_DIM;
    spr.fillRect(i*tw, SCR_H-22, tw-1, 22, bg);
    spr.setTextColor(fg); spr.setTextSize(1);
    spr.setCursor(i*tw+4, SCR_H-14);
    spr.print(tabs[i]);
  }
}

void drawMainScreen(){
  int y=24;
  // Mood
  uint16_t mc=moodColor(jarvis.mood);
  spr.fillRoundRect(4,y,100,30,8,mc);
  spr.setTextColor(C_BG); spr.setTextSize(2);
  spr.setCursor(10,y+8);spr.print(moodEmoji(jarvis.mood));

  // Status
  spr.setTextSize(1); spr.setTextColor(C_DIM);
  spr.setCursor(110,y+4); spr.print(primeConnected?"PRIME: OK":"PRIME: OFF");
  spr.setCursor(110,y+16); spr.print("IP: ");spr.print(cfgPrimeIP.length()?cfgPrimeIP:"---");
  y+=38;

  // Reply bubble
  spr.drawRoundRect(4,y,SCR_W-8,80,8,mc);
  spr.setTextColor(C_WHITE); spr.setTextSize(1);
  // Word-wrap reply
  String txt = jarvis.busy ? "JARVIS يفكر..." : (jarvis.reply.length()>0?jarvis.reply:"في انتظار JARVIS...");
  int cx=10,cy=y+6,maxW=SCR_W-20;
  String word="",line="";
  txt+=" ";
  for(size_t i=0;i<txt.length();i++){
    char c=txt[i];
    if(c==' '||c=='\n'){
      if((line.length()+word.length()+1)*6>maxW){spr.setCursor(cx,cy);spr.print(line);cy+=10;line="";}
      if(word.length()){if(line.length()) line+=" ";line+=word;}word="";
      if(c=='\n'||cy>y+72) break;
    } else word+=c;
  }
  if(line.length()){spr.setCursor(cx,cy);spr.print(line);}
  y+=88;

  // Stats row
  spr.setTextSize(1);
  spr.setTextColor(C_YELLOW); spr.setCursor(4,y); spr.print("BT:"); spr.print(victimCount);
  spr.setTextColor(C_CYAN); spr.setCursor(60,y); spr.print("WiFi:"); spr.print(wifiNetCount);
  spr.setTextColor(jarvis.chaos?C_RED:C_GREEN); spr.setCursor(130,y); spr.print("CHAOS:"); spr.print(jarvis.chaos?"ON":"OFF");
  y+=14;

  // Event message
  if(millis()<msgUntil&&msgText.length()){
    spr.fillRoundRect(4,y,SCR_W-8,20,6,0x1082);
    spr.setTextColor(C_ORANGE); spr.setCursor(8,y+6);
    String m=msgText; if(m.length()>48) m=m.substring(0,45)+"...";
    spr.print(m);
  }
}

void drawBtScreen(){
  spr.setTextColor(C_EYE); spr.setTextSize(2);
  spr.setCursor(4,24); spr.print("BT VICTIMS: "); spr.print(victimCount);
  int y=46;
  for(int i=0;i<min(victimCount,8);i++){
    int pct=max(0,min(100,(victims[i].rssi+100)*2));
    uint16_t bc=pct>60?C_GREEN:(pct>30?C_YELLOW:C_RED);
    spr.fillRect(4,y,pct*0.8,6,bc);
    spr.setTextColor(C_WHITE); spr.setTextSize(1);
    spr.setCursor(4,y+8);
    String n=victims[i].name.length()?victims[i].name:victims[i].addr;
    if(n.length()>30) n=n.substring(0,27)+"...";
    spr.print(n);
    spr.setTextColor(C_DIM); spr.setCursor(240,y+8); spr.print(victims[i].rssi);
    y+=22;
    if(y>SCR_H-25) break;
  }
  if(!victimCount){
    spr.setTextColor(C_DIM); spr.setTextSize(1);
    spr.setCursor(80,100); spr.print("لا ضحايا بعد...");
    spr.setCursor(50,114); spr.print("فعّل CHAOS MODE في JARVIS");
  }
}

void drawWifiScreen(){
  spr.setTextColor(C_EYE); spr.setTextSize(2);
  spr.setCursor(4,24); spr.print("WiFi SCAN: "); spr.print(wifiNetCount);
  int y=46;
  for(int i=0;i<min(wifiNetCount,7);i++){
    int pct=max(0,min(100,(wifiNets[i].rssi+100)*2));
    uint16_t bc=pct>60?C_GREEN:(pct>30?C_YELLOW:C_RED);
    spr.fillRect(4,y,pct*0.8,5,bc);
    spr.setTextColor(wifiNets[i].enc?C_WHITE:C_GREEN);
    spr.setTextSize(1); spr.setCursor(4,y+7);
    String s=wifiNets[i].ssid; if(!s.length()) s="(hidden)";
    if(s.length()>26) s=s.substring(0,23)+"..";
    spr.print(s);
    spr.setTextColor(C_DIM); spr.setCursor(220,y+7);
    spr.print("ch"); spr.print(wifiNets[i].ch);
    spr.setCursor(265,y+7); spr.print(wifiNets[i].rssi);
    y+=20;
    if(y>SCR_H-25) break;
  }
  if(!wifiNetCount){
    spr.setTextColor(C_DIM); spr.setTextSize(1);
    spr.setCursor(60,100); spr.print("اضغط 'WiFi Scan' في JARVIS");
  }
}

void drawCmdScreen(){
  spr.setTextColor(C_EYE); spr.setTextSize(2);
  spr.setCursor(4,24); spr.print("CONSOLE CMD");

  // Buttons
  struct Cmd { const char *label; uint16_t col; const char *cmd; };
  Cmd cmds[]={
    {"CHAOS ON",  C_RED,    "chaos_on"},
    {"CHAOS OFF", C_GREEN,  "chaos_off"},
    {"SCAN WiFi", C_CYAN,   "wifi_scan"},
    {"Mood:Happy",C_YELLOW, "mood"},
    {"Mood:Angry",C_RED,    "mood"},
    {"WAKE UP",   C_EYE,    "say"},
  };
  int cols=3, rows=2;
  int bw=(SCR_W-16)/cols, bh=45;
  for(int i=0;i<6;i++){
    int bx=8+(i%cols)*bw, by=50+(i/cols)*bh;
    spr.fillRoundRect(bx,by,bw-4,bh-4,8,cmds[i].col);
    spr.setTextColor(C_BG); spr.setTextSize(1);
    spr.setCursor(bx+4,by+16);
    spr.print(cmds[i].label);
  }

  // Show connection status
  spr.setTextColor(primeConnected?C_GREEN:C_RED);
  spr.setTextSize(1); spr.setCursor(4,SCR_H-30);
  spr.print(primeConnected?"JARVIS متصل ✓":"JARVIS غير متصل ✗ — ");
  if(!primeConnected) spr.print(cfgPrimeIP);
}

void handleTouch(int tx, int ty){
  // Tab bar touches (bottom 22px)
  if(ty >= SCR_H-22){
    int tab = tx / (SCR_W/4);
    currentScreen = (Screen)tab;
    return;
  }
  // CMD screen button touches
  if(currentScreen == S_CMD && ty >= 50 && ty < 50+2*45){
    int col=(tx-8)/((SCR_W-16)/3);
    int row=(ty-50)/45;
    int idx=row*3+col;
    switch(idx){
      case 0: sendToPrime("chaos_on"); break;
      case 1: sendToPrime("chaos_off"); break;
      case 2: { WiFiClient c; HTTPClient h; h.begin(c,"http://"+cfgPrimeIP+"/api/wifi_scan"); h.GET(); h.end(); } break;
      case 3: sendToPrime("mood","mood","happy"); break;
      case 4: sendToPrime("mood","mood","angry"); break;
      case 5: sendToPrime("say","text","CONSOLE calling JARVIS!"); break;
    }
  }
}

void render(){
  spr.fillSprite(C_BG);
  drawStatusBar();
  switch(currentScreen){
    case S_MAIN:    drawMainScreen(); break;
    case S_VICTIMS: drawBtScreen(); break;
    case S_WIFI:    drawWifiScreen(); break;
    case S_CMD:     drawCmdScreen(); break;
  }
  drawTabBar();
  spr.pushSprite(0,0);
}

void bootAnimation(){
  tft.fillScreen(C_BG);
  tft.setTextSize(3); tft.setTextColor(C_EYE);
  tft.setCursor(40, 80); tft.print("CONSOLE");
  tft.setTextSize(1); tft.setTextColor(C_DIM);
  tft.setCursor(80, 130); tft.print("JARVIS Team v1.0");
  delay(1500);
}

// ─── Web Setup Page ───────────────────────────────────────────
String setupPage(){
  String h="<!DOCTYPE html><html dir='rtl'><head><meta charset='utf-8'><meta name='viewport' content='width=device-width,initial-scale=1'>";
  h+="<style>body{font-family:Tahoma;background:#0a0f14;color:#e6f1f5;padding:16px}";
  h+="input{width:100%;padding:10px;border-radius:8px;border:1px solid #24364a;background:#0b131a;color:#e6f1f5;margin:4px 0;font-size:16px}";
  h+="button{padding:12px;border:0;border-radius:8px;background:#00e5ff;color:#002;font-weight:700;width:100%;font-size:16px;cursor:pointer}</style></head><body>";
  h+="<h2 style='color:#00e5ff'>JARVIS CONSOLE Setup</h2>";
  h+="<form method='POST' action='/save'>";
  h+="<label>WiFi SSID</label><input name='ssid' value='"+cfgSsid+"'>";
  h+="<label>WiFi Password</label><input name='pass' type='password'>";
  h+="<label>JARVIS PRIME IP (192.168.x.x)</label><input name='prime_ip' placeholder='192.168.69.121' value='"+cfgPrimeIP+"'>";
  h+="<br><br><button>حفظ وإعادة تشغيل</button></form>";
  h+="</body></html>";
  return h;
}

// ─── Setup ────────────────────────────────────────────────────
void setup(){
  Serial.begin(115200);

  // TFT
  tft.init();
  tft.setRotation(1); // landscape
  tft.fillScreen(C_BG);

  // Sprite (double buffer)
  spr.createSprite(SCR_W, SCR_H);
  spr.setColorDepth(16);

  // Touch
  pinMode(TOUCH_CS, OUTPUT);
  digitalWrite(TOUCH_CS, HIGH);
  pinMode(TOUCH_IRQ, INPUT);

  prefs.begin("console", false);
  cfgSsid   = prefs.getString("ssid","");
  cfgPass   = prefs.getString("pass","");
  cfgPrimeIP= prefs.getString("prime_ip","");

  bootAnimation();

  // WiFi
  if(cfgSsid.length()){
    WiFi.mode(WIFI_STA);
    WiFi.begin(cfgSsid.c_str(), cfgPass.c_str());
    tft.setCursor(60,160); tft.setTextColor(C_DIM); tft.setTextSize(1);
    tft.print("Connecting to "); tft.print(cfgSsid);
    uint32_t t0=millis();
    while(WiFi.status()!=WL_CONNECTED && millis()-t0<15000) delay(200);
    if(WiFi.status()==WL_CONNECTED){
      apMode=false;
      tft.setCursor(60,175); tft.setTextColor(C_GREEN);
      tft.print("Connected! IP: "); tft.print(WiFi.localIP());
      delay(1500);
    } else {
      apMode=true;
    }
  } else {
    apMode=true;
  }

  if(apMode){
    WiFi.softAP("Console-Setup");
    tft.setCursor(20,160); tft.setTextColor(C_ACC); tft.setTextSize(1);
    tft.print("Setup: Connect to Console-Setup");
    tft.setCursor(40,175); tft.print("Then open: 192.168.4.1");
    delay(2000);
  }

  // Web server
  server.on("/", HTTP_GET, [](){server.send(200,"text/html; charset=utf-8",setupPage());});
  server.on("/save", HTTP_POST, [](){
    String s=server.arg("ssid"),p=server.arg("pass"),pi=server.arg("prime_ip");
    if(s.length()) prefs.putString("ssid",s);
    if(p.length()) prefs.putString("pass",p);
    if(pi.length()) prefs.putString("prime_ip",pi);
    server.send(200,"text/html","<meta charset='utf-8'>انحفظ. إعادة تشغيل...");
    delay(1200); ESP.restart();
  });
  // JARVIS notifications endpoint
  server.on("/api/jarvis", HTTP_POST, handleJarvisMsg);
  server.on("/api/state", HTTP_GET, [](){
    // CONSOLE state للـ JARVIS
    JsonDocument d;
    d["connected"]=true;
    d["ip"]=WiFi.localIP().toString();
    d["victims_shown"]=victimCount;
    String b; serializeJson(d,b);
    server.send(200,"application/json",b);
  });
  server.begin();
}

// ─── Loop ─────────────────────────────────────────────────────
void loop(){
  server.handleClient();

  uint32_t now=millis();

  // جلب حالة JARVIS كل 4 ثواني
  if(!apMode && now-lastPrimeFetch>4000){
    lastPrimeFetch=now;
    fetchPrimeState();
  }

  // Touch
  int tx,ty;
  if(getTouchXY(tx,ty)){
    if(!touchDown){ touchDown=true; touchT0=now; handleTouch(tx,ty); }
  } else {
    touchDown=false;
  }

  // Render كل 50ms
  if(now-lastRender>50){
    lastRender=now;
    render();
  }
}
