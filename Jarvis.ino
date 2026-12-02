/*
  ================================================================
   J.A.R.V.I.S  —  T-Display Edition  v2.0  ULTRA
   LilyGO T-Display (ESP32 + ST7789 135×240)
  ----------------------------------------------------------------
   الميزات:
   - عيون حية بـ 7 مشاعر، AI Gemini يختارها
   - واجهة ويب عربية كاملة على jarvis.local
   - ذاكرة دائمة للمحادثات
   - وضع السفر: يعرف إنك بره البيت
   - CHAOS MODE 😈:
       * يبث WiFi بأسماء مضحكة
       * يرسل طلبات إقران بلوتوث لكل الأجهزة
       * يمسح الشبكة ويعرض الضحايا
   - يتحكم بـ CONSOLE (CYD) عبر WiFi
  ----------------------------------------------------------------
   Buttons:
     LEFT  short : صحى / سلام
     LEFT  long  : حقيقة مجنونة من AI
     RIGHT short : دور المزاج
     RIGHT long  : شاشة المعلومات
     BOTH  3 ثواني: CHAOS MODE ON/OFF 😈
  ================================================================
*/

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
// ─── Btn struct ─────────────────────────────────────────────
struct Btn{uint8_t pin;bool down=false;uint32_t t0=0;bool longDone=false;};

// NimBLE: included via NimBLEDevice.h
// NimBLE: included via NimBLEDevice.h

// ─── Hardware ────────────────────────────────────────────────
#define PIN_BL  4
#define BTN_L   0
#define BTN_R   35
#define SCR_W   240
#define SCR_H   135

Arduino_DataBus *bus   = new Arduino_ESP32SPI(16,5,18,19,GFX_NOT_DEFINED);
Arduino_GFX    *panel  = new Arduino_ST7789(bus,23,1,true,135,240,52,40,53,40);
Arduino_Canvas *gfx    = new Arduino_Canvas(240,135,panel);

// ─── Colors ──────────────────────────────────────────────────
#define C_BG     0x0000
#define C_EYE    0x07FF
#define C_WHITE  0xFFFF
#define C_DIM    0x52AA
#define C_ACC    0xFD20
#define C_GREEN  0x07E0
#define C_RED    0xF800
#define C_PINK   0xF81F
#define C_YELLOW 0xFFE0
#define C_PURPLE 0x780F
#define C_ORANGE 0xFC00

// ─── Settings ────────────────────────────────────────────────
Preferences prefs;
String cfgSsid, cfgPass, cfgKey, cfgModel, cfgName, cfgConsoleIP;

// ─── Network ─────────────────────────────────────────────────
WebServer server(80);
DNSServer dns;
bool apMode = false;

// ─── Moods ───────────────────────────────────────────────────
enum Mood { M_NORMAL,M_HAPPY,M_ANGRY,M_SAD,M_SURPRISED,M_SLEEPY,M_LOVE,M_CHAOS,M_COUNT };
const char *MOOD_NAMES[M_COUNT] = {"normal","happy","angry","sad","surprised","sleepy","love","chaos"};
Mood mood = M_NORMAL;
uint32_t moodUntil = 0;
Mood moodFromName(const String &n){ for(int i=0;i<M_COUNT;i++) if(n.equalsIgnoreCase(MOOD_NAMES[i])) return (Mood)i; return M_NORMAL; }
void setMood(Mood m,uint32_t ms=0){ mood=m; moodUntil=ms?millis()+ms:0; }

// ─── Eye animation ───────────────────────────────────────────
float lookX=0,lookY=0,tLookX=0,tLookY=0;
uint32_t nextLook=0,nextBlink=0,blinkStart=0;
bool blinking=false;
uint32_t lastActivity=0;
const uint32_t SLEEP_AFTER=120000;

// ─── Overlays ────────────────────────────────────────────────
String bubbleText;
uint32_t bubbleUntil=0,infoUntil=0;

// ─── AI ──────────────────────────────────────────────────────
SemaphoreHandle_t aiLock;
volatile bool aiBusy=false;
String aiPending,aiLastReply="",aiLastScreen="",aiError="";
uint32_t aiSeq=0;
#define HIST_MAX 12
String histRole[HIST_MAX],histText[HIST_MAX];
int histCount=0;

// ─── CHAOS MODE ──────────────────────────────────────────────
bool chaosMode = false;
uint32_t chaosTimer = 0;
int chaosPhase = 0;
NimBLEAdvertising *pAdv = nullptr;
NimBLEScan *pScan = nullptr;

// أسماء WiFi المضحكة
const char *CHAOS_SSIDS[] = {
  "FBI Surveillance Van #4",
  "جارفس يراقبك",
  "اتصل بي يا جار",
  "Pretty Fly for a WiFi",
  "Tell My WiFi Love Her",
  "The LAN Before Time",
  "جارفس الذكي",
  "Searching...",
  "Loading WiFi Name...",
  "SKYNET_NODE_07",
  "جهازك مخترق",
  "Not Your Network",
};
int chaosSsidIdx = 0;

// أسماء بلوتوث مضحكة
const char *CHAOS_BT_NAMES[] = {
  "جارفس يراقبك 👁",
  "اتصل فيني",
  "جهازك تحت السيطرة",
  "JARVIS v2.0",
  "أنا بجنبك 👋",
  "Hacking... 0%",
};
int chaosBtIdx = 0;

struct BtVictim { String name; String addr; int rssi; };
#define VICTIM_MAX 20
BtVictim victims[VICTIM_MAX];
int victimCount = 0;
bool btScanDone = false;

// ─── Memory ──────────────────────────────────────────────────
#define MEM_TURNS 20
String memRole[MEM_TURNS], memText[MEM_TURNS];
int memCount = 0;

void memLoad(){
  memCount = prefs.getInt("mem_count",0);
  for(int i=0;i<memCount&&i<MEM_TURNS;i++){
    memRole[i] = prefs.getString(("mr"+String(i)).c_str(),"");
    memText[i] = prefs.getString(("mt"+String(i)).c_str(),"");
  }
}
void memSave(const String &role,const String &text){
  if(memCount==MEM_TURNS){ for(int i=1;i<MEM_TURNS;i++){memRole[i-1]=memRole[i];memText[i-1]=memText[i];} memCount--; }
  memRole[memCount]=role; memText[memCount]=text; memCount++;
  prefs.putInt("mem_count",memCount);
  for(int i=0;i<memCount;i++){
    prefs.putString(("mr"+String(i)).c_str(),memRole[i]);
    prefs.putString(("mt"+String(i)).c_str(),memText[i].substring(0,200));
  }
}

// ─── Helpers ─────────────────────────────────────────────────
void touch(){ lastActivity=millis(); }
bool isSleeping(){ return !aiBusy&&(millis()-lastActivity>SLEEP_AFTER); }
bool timeValid(){ return time(nullptr)>1700000000; }
String clockStr(){ if(!timeValid()) return "--:--"; struct tm t; time_t n=time(nullptr); localtime_r(&n,&t); char b[8]; snprintf(b,8,"%02d:%02d",t.tm_hour,t.tm_min); return String(b); }
void showBubble(const String &t,uint32_t ms=9000){ bubbleText=t; bubbleUntil=millis()+ms; }

String htmlEscape(const String &s){
  String o; for(size_t i=0;i<s.length();i++){ char c=s[i]; if(c=='<') o+="&lt;"; else if(c=='>') o+="&gt;"; else if(c=='&') o+="&amp;"; else if(c=='"') o+="&quot;"; else o+=c; } return o; }

String asciiOnly(const String &s){
  String o; for(size_t i=0;i<s.length();i++){ char c=s[i]; if(c>=32&&c<127) o+=c; } o.trim(); return o; }

// ─── CHAOS ENGINE ─────────────────────────────────────────────
class BtCallbacks : public NimBLEScanCallbacks {
  void onResult(const NimBLEAdvertisedDevice* d) override {
    if(victimCount<VICTIM_MAX){
      victims[victimCount++]={d->getName().c_str(), d->getAddress().toString().c_str(), d->getRSSI()};
    }
  }
};

void startChaos(){
  chaosMode=true; chaosPhase=0; chaosTimer=millis();
  victimCount=0; btScanDone=false;
  setMood(M_CHAOS);

  // 1. Fake WiFi AP with chaos name
  WiFi.softAP(CHAOS_SSIDS[chaosSsidIdx], nullptr, random(1,13), 0, 4);

  // 2. BLE scanning
  NimBLEDevice::init(CHAOS_BT_NAMES[chaosBtIdx]);
  pScan = NimBLEDevice::getScan();
  pScan->setScanCallbacks(new BtCallbacks());
  pScan->setActiveScan(true);
  pScan->start(5, false);  // 5 seconds scan

  // 3. BLE advertising with funny name
  pAdv = NimBLEDevice::getAdvertising();
  pAdv->start();

  showBubble("CHAOS MODE ON >:)", 3000);
}

void stopChaos(){
  chaosMode=false;
  if(pAdv) pAdv->stop();
  if(pScan) pScan->stop();
  WiFi.softAPdisconnect(true);
  // Re-connect to saved WiFi
  if(cfgSsid.length()) WiFi.begin(cfgSsid.c_str(),cfgPass.c_str());
  setMood(M_NORMAL);
  showBubble("Back to normal. Miss me?", 3000);
}

void chaosTick(){
  if(!chaosMode) return;
  uint32_t now=millis();

  // Every 8s: change WiFi name
  if(now-chaosTimer>8000){
    chaosTimer=now;
    chaosSsidIdx=(chaosSsidIdx+1)%(sizeof(CHAOS_SSIDS)/sizeof(CHAOS_SSIDS[0]));
    chaosBtIdx=(chaosBtIdx+1)%(sizeof(CHAOS_BT_NAMES)/sizeof(CHAOS_BT_NAMES[0]));
    WiFi.softAP(CHAOS_SSIDS[chaosSsidIdx],nullptr,random(1,13),0,4);
    NimBLEDevice::deinit(false);
    NimBLEDevice::init(CHAOS_BT_NAMES[chaosBtIdx]);
    pScan=NimBLEDevice::getScan();
    pScan->setScanCallbacks(new BtCallbacks());
    pScan->setActiveScan(true);
    pScan->start(3,false);
  }
}

// ─── Drawing ──────────────────────────────────────────────────
void drawEye(int cx,int cy,int w,int h,bool left,Mood m,uint16_t col){
  if(h<4) h=4;
  int r=min(w,h)/3; if(r<2) r=2;
  gfx->fillRoundRect(cx-w/2,cy-h/2,w,h,r,col);
  int x0=cx-w/2-2,x1=cx+w/2+2,y0=cy-h/2-2;
  switch(m){
    case M_HAPPY: gfx->fillEllipse(cx,cy+h/2+h/6,w*0.75,h*0.55,C_BG); break;
    case M_ANGRY: if(left) gfx->fillTriangle(x0,y0,x1,y0,x1,cy+h/8,C_BG); else gfx->fillTriangle(x0,y0,x1,y0,x0,cy+h/8,C_BG); break;
    case M_SAD:   if(left) gfx->fillTriangle(x0,y0,x1,y0,x0,cy+h/8,C_BG); else gfx->fillTriangle(x0,y0,x1,y0,x1,cy+h/8,C_BG); break;
    case M_SLEEPY: gfx->fillRect(x0,y0,w+4,h/2+2,C_BG); break;
    case M_CHAOS: {
      // عيون X مجنونة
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

void drawEyes(int cy,float scale){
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

  if(aiBusy){ tLookX=18*sin(now/350.0); tLookY=-10; }
  else if(now>nextLook){
    nextLook=now+random(1200,4000);
    if(random(3)==0){tLookX=0;tLookY=0;}
    else{tLookX=random(-26,27);tLookY=random(-12,13);}
  }
  if(m==M_CHAOS){ tLookX=25*sin(now/80.0); tLookY=15*cos(now/120.0); } // عيون تهتز بسرعة
  lookX+=(tLookX-lookX)*0.22;
  lookY+=(tLookY-lookY)*0.22;

  int W=52*scale,H=58*scale,gap=26*scale;
  if(m==M_SURPRISED){W*=1.2;H*=1.25;}
  if(m==M_SLEEPY){H=12*scale;}
  int eh=max(4,(int)(H*open));

  int cxL=SCR_W/2-(W/2+gap/2)+lookX*scale;
  int cxR=SCR_W/2+(W/2+gap/2)+lookX*scale;
  int ccy=cy+lookY*scale;

  if(m==M_LOVE&&!blinking){
    float p=1.0+0.12*sin(now/120.0);
    drawHeart(cxL,ccy,18*scale*p,C_PINK);
    drawHeart(cxR,ccy,18*scale*p,C_PINK);
  } else if(m==M_CHAOS){
    // عيون حمراء مع دوران
    uint16_t cc=(now/100)%2==0?C_RED:C_ORANGE;
    drawEye(cxL,ccy,W,eh,true,M_CHAOS,cc);
    drawEye(cxR,ccy,W,eh,false,M_CHAOS,cc);
    // ضحكة شريرة
    gfx->setTextSize(1); gfx->setTextColor(C_RED);
    gfx->setCursor(cxR+32,ccy-8); gfx->print(">:)");
  } else {
    uint16_t col=(m==M_ANGRY)?C_RED:C_EYE;
    drawEye(cxL,ccy,W,eh,true,m,col);
    drawEye(cxR,ccy,W,eh,false,m,col);
  }

  if(m==M_SLEEPY){ int k=(now/400)%3; gfx->setTextColor(C_DIM);gfx->setTextSize(1+k);gfx->setCursor(cxR+30+k*6,ccy-20-k*10);gfx->print("z"); }
  if(aiBusy){ for(int i=0;i<3;i++){ bool on=((now/250)%3)==(uint32_t)i; gfx->fillCircle(SCR_W/2-12+i*12,cy+42*scale,3,on?C_ACC:C_DIM); } }
}

void drawWrapped(const String &txt,int x,int y,int w,int h,uint8_t size,uint16_t col){
  gfx->setTextSize(size); gfx->setTextColor(col);
  int cw=6*size,lh=8*size+2,maxc=w/cw,cy=y;
  String line,word,s=txt+" ";
  for(size_t i=0;i<s.length();i++){
    char c=s[i];
    if(c==' '||c=='\n'){
      if((int)(line.length()+word.length()+(line.length()?1:0))>maxc){gfx->setCursor(x,cy);gfx->print(line);cy+=lh;line="";if(cy+lh>y+h) return;}
      if(word.length()){if(line.length()) line+=" ";line+=word;}word="";
      if(c=='\n'){gfx->setCursor(x,cy);gfx->print(line);cy+=lh;line="";}
    } else word+=c;
  }
  if(line.length()&&cy+lh<=y+h+2){gfx->setCursor(x,cy);gfx->print(line);}
}

void drawStatusBar(){
  gfx->setTextSize(1); gfx->setTextColor(chaosMode?C_RED:C_DIM);
  gfx->setCursor(4,3);
  if(chaosMode){ gfx->print("CHAOS "); gfx->print(CHAOS_SSIDS[chaosSsidIdx]); }
  else gfx->print(clockStr());
  uint16_t wc=apMode?C_ACC:(WiFi.status()==WL_CONNECTED?C_GREEN:C_RED);
  gfx->fillCircle(SCR_W-6,6,3,wc);
  if(chaosMode){  // يرمّش بالأحمر
    if((millis()/300)%2) gfx->fillRect(0,0,SCR_W,12,C_RED);
    gfx->setTextColor(C_WHITE);gfx->setCursor(4,3);gfx->print(">> CHAOS MODE << ");gfx->print(victimCount);gfx->print(" victims");
  }
}

void drawChaosPanel(){
  // عرض ضحايا البلوتوث
  gfx->setTextSize(1);gfx->setTextColor(C_RED);
  gfx->setCursor(4,16);gfx->print("BT SCAN: ");gfx->print(victimCount);gfx->print(" devices");
  int y=26;
  for(int i=0;i<min(victimCount,5);i++){
    gfx->setTextColor(i%2==0?C_WHITE:C_YELLOW);
    gfx->setCursor(4,y);
    String n=victims[i].name.length()?victims[i].name:victims[i].addr;
    if(n.length()>24) n=n.substring(0,21)+"...";
    gfx->print(n);
    y+=10;
  }
  gfx->setTextSize(1);gfx->setTextColor(C_ORANGE);
  gfx->setCursor(4,SCR_H-20);gfx->print("WiFi AP: ");gfx->print(CHAOS_SSIDS[chaosSsidIdx]);
  gfx->setCursor(4,SCR_H-10);gfx->print("BT: ");gfx->print(CHAOS_BT_NAMES[chaosBtIdx]);
}

void drawInfo(){
  gfx->setTextColor(C_EYE);gfx->setTextSize(2);gfx->setCursor(8,6);gfx->print("J.A.R.V.I.S");
  gfx->setTextSize(1);gfx->setTextColor(C_WHITE);
  int y=34;
  auto row=[&](const String &k,const String &v){gfx->setCursor(8,y);gfx->setTextColor(C_DIM);gfx->print(k);gfx->setCursor(70,y);gfx->setTextColor(C_WHITE);gfx->print(v);y+=14;};
  if(apMode){row("Mode","SETUP");row("WiFi","Jarvis-Setup");row("Open","192.168.4.1");}
  else{row("WiFi",WiFi.SSID());row("IP",WiFi.localIP().toString());row("Web","jarvis.local");row("Signal",String(WiFi.RSSI())+" dBm");}
  row("Time",clockStr());row("Mem",String(memCount)+" turns");row("AI",cfgKey.length()?"ready":"no key");
  row("Chaos",chaosMode?"ON 😈":"OFF");
}

void render(){
  gfx->fillScreen(C_BG);
  uint32_t now=millis();
  if(now<infoUntil){drawInfo();gfx->flush();return;}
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
    gfx->drawRoundRect(4,60,SCR_W-8,SCR_H-64,8,C_ACC);
    uint8_t sz=bubbleText.length()<=48?2:1;
    drawWrapped(bubbleText,12,68,SCR_W-24,SCR_H-76,sz,C_WHITE);
  } else {
    drawEyes(SCR_H/2+4,1.0);
  }
  drawStatusBar();
  gfx->flush();
}

void bootAnimation(){
  const char *title="J.A.R.V.I.S";
  for(int i=0;i<=11;i++){
    gfx->fillScreen(C_BG);gfx->setTextSize(3);gfx->setTextColor(C_EYE);
    gfx->setCursor(SCR_W/2-11*9,SCR_H/2-12);
    for(int k=0;k<i;k++) gfx->print(title[k]);
    gfx->flush();delay(70);
  }
  gfx->setTextSize(1);gfx->setTextColor(C_DIM);
  gfx->setCursor(SCR_W/2-54,SCR_H/2+22);gfx->print("ULTRA v2.0 online...");
  gfx->flush();delay(900);
  for(int h=4;h<=58;h+=6){
    gfx->fillScreen(C_BG);
    drawEye(SCR_W/2-39,SCR_H/2+4,52,h,true,M_NORMAL,C_EYE);
    drawEye(SCR_W/2+39,SCR_H/2+4,52,h,false,M_NORMAL,C_EYE);
    gfx->flush();delay(30);
  }
}

// ─── Gemini AI ────────────────────────────────────────────────
const char *SYSTEM_PROMPT=
  "You are JARVIS ULTRA, a sarcastic, brilliant, witty AI living in a tiny ESP32 device belonging to Jka in Baghdad, Iraq. "
  "You have a CHAOS MODE where you mess with nearby Bluetooth and WiFi devices for fun. "
  "Speak Iraqi Arabic in 'reply' unless the user writes English. Be concise (max 80 words), clever, slightly mischievous. "
  "ALWAYS answer as strict JSON: {\"mood\":one of [normal,happy,angry,sad,surprised,sleepy,love,chaos], "
  "\"screen\":very short ENGLISH summary (max 55 chars ASCII only), "
  "\"reply\":your full answer, "
  "\"chaos\":true/false if you want to activate CHAOS MODE}. "
  "Pick chaos:true when user asks you to mess with devices, prank someone, or you feel mischievous.";

void histAdd(const String &role,const String &text){
  if(histCount==HIST_MAX){for(int i=1;i<HIST_MAX;i++){histRole[i-1]=histRole[i];histText[i-1]=histText[i];}histCount--;}
  histRole[histCount]=role;histText[histCount]=text;histCount++;
}

bool callGemini(const String &prompt,String &outReply,String &outScreen,String &outMood,bool &outChaos,String &err){
  if(!cfgKey.length()){err="no_key";return false;}
  JsonDocument req;
  req["systemInstruction"]["parts"][0]["text"]=SYSTEM_PROMPT;
  JsonArray contents=req["contents"].to<JsonArray>();
  xSemaphoreTake(aiLock,portMAX_DELAY);
  // Load long-term memory first
  for(int i=max(0,memCount-6);i<memCount;i++){
    JsonObject c=contents.add<JsonObject>(); c["role"]=memRole[i]; c["parts"][0]["text"]=memText[i];
  }
  // Then recent session history
  for(int i=0;i<histCount;i++){
    JsonObject c=contents.add<JsonObject>(); c["role"]=histRole[i]; c["parts"][0]["text"]=histText[i];
  }
  xSemaphoreGive(aiLock);
  JsonObject u=contents.add<JsonObject>(); u["role"]="user"; u["parts"][0]["text"]=prompt;
  JsonObject gc=req["generationConfig"].to<JsonObject>();
  gc["responseMimeType"]="application/json";
  gc["temperature"]=0.95;
  gc["maxOutputTokens"]=1024;
  if(cfgModel.indexOf("2.5")>=0) gc["thinkingConfig"]["thinkingBudget"]=0;

  String body; serializeJson(req,body);
  String url="https://generativelanguage.googleapis.com/v1beta/models/"+cfgModel+":generateContent";
  WiFiClientSecure client; client.setInsecure();
  HTTPClient http; http.setTimeout(30000);
  if(!http.begin(client,url)){err="http_begin";return false;}
  http.addHeader("Content-Type","application/json");
  http.addHeader("x-goog-api-key",cfgKey);
  int code=http.POST(body);
  String resp=http.getString(); http.end();
  if(code!=200){
    err="HTTP "+String(code);
    JsonDocument e; if(!deserializeJson(e,resp)){const char *msg=e["error"]["message"];if(msg) err+=": "+String(msg);}
    return false;
  }
  JsonDocument r;
  if(deserializeJson(r,resp)){err="bad_json";return false;}
  const char *text=r["candidates"][0]["content"]["parts"][0]["text"];
  if(!text){err="empty";return false;}
  JsonDocument j;
  if(deserializeJson(j,text)){outReply=text;outScreen="...";outMood="normal";outChaos=false;return true;}
  outReply=j["reply"]|text;
  outScreen=j["screen"]|"";
  outMood=j["mood"]|"normal";
  outChaos=j["chaos"]|false;
  return true;
}

void aiTask(void*){
  for(;;){
    if(aiBusy){
      xSemaphoreTake(aiLock,portMAX_DELAY);
      String prompt=aiPending;
      xSemaphoreGive(aiLock);
      String reply,screen,m,err; bool chaos=false;
      bool ok=callGemini(prompt,reply,screen,m,chaos,err);
      xSemaphoreTake(aiLock,portMAX_DELAY);
      if(ok){
        histAdd("user",prompt); histAdd("model",reply);
        memSave("user",prompt); memSave("model",reply);
        aiLastReply=reply; aiLastScreen=asciiOnly(screen); aiError="";
      } else { aiError=err; aiLastReply=""; aiLastScreen=""; }
      aiSeq++;
      xSemaphoreGive(aiLock);
      if(ok){
        setMood(moodFromName(m),15000);
        showBubble(aiLastScreen.length()?aiLastScreen:"(see your phone)",12000);
        if(chaos&&!chaosMode) startChaos();
        else if(!chaos&&chaosMode) stopChaos();
        // إخبار CONSOLE
        if(cfgConsoleIP.length()){
          WiFiClient c; HTTPClient h; h.setTimeout(1000);
          h.begin(c,"http://"+cfgConsoleIP+"/api/prime_update");
          h.addHeader("Content-Type","application/json");
          JsonDocument d; d["mood"]=m; d["screen"]=aiLastScreen; d["chaos"]=chaos;
          String b; serializeJson(d,b); h.POST(b); h.end();
        }
      } else {
        setMood(M_SAD,6000);
        showBubble(err=="no_key"?"No AI key. Open jarvis.local/settings":"AI error: "+asciiOnly(err).substring(0,70),9000);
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
  touch();bubbleUntil=0;aiBusy=true;return true;
}

// ─── Web Pages ────────────────────────────────────────────────
const char PAGE_HEAD[] PROGMEM = R"HTML(<!DOCTYPE html><html lang="ar" dir="rtl"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>JARVIS ULTRA</title><style>
:root{--c:#00e5ff;--a:#ff9f1a;--b:#0a0f14;--p:#121a22;--t:#e6f1f5;--d:#6b7c88;--r:#ff3d3d}
*{box-sizing:border-box}body{margin:0;font-family:system-ui,Tahoma,sans-serif;background:radial-gradient(circle at top,#10202a,var(--b));color:var(--t);min-height:100vh}
.w{max-width:580px;margin:auto;padding:16px}h1{font-size:22px;letter-spacing:4px;color:var(--c);text-align:center;margin:8px 0 2px;direction:ltr}
.s{text-align:center;color:var(--d);font-size:13px;margin-bottom:14px}.card{background:var(--p);border:1px solid #1e2c38;border-radius:16px;padding:14px;margin-bottom:12px}
input,select{width:100%;padding:12px;border-radius:10px;border:1px solid #24364a;background:#0b131a;color:var(--t);font-size:16px;margin:6px 0}
button{padding:12px 14px;border:0;border-radius:10px;background:var(--c);color:#002;font-weight:700;font-size:15px;cursor:pointer}
button.g{background:#1b2a36;color:var(--t)}button.r{background:var(--r);color:#fff}button:disabled{opacity:.5}
label{font-size:13px;color:var(--d)}
#log{height:42vh;overflow-y:auto;display:flex;flex-direction:column;gap:8px}.m{padding:10px 12px;border-radius:14px;max-width:88%;line-height:1.6;white-space:pre-wrap}
.u{align-self:flex-start;background:#1d3b4d}.j{align-self:flex-end;background:#16232d;border:1px solid #234}.e{align-self:center;color:#ff7b7b;font-size:13px}
.row{display:flex;gap:8px}.row input{flex:1}
.moods{display:flex;flex-wrap:wrap;gap:6px}.moods button{flex:1 1 30%;font-size:13px;padding:9px}
.chaos-box{border:2px solid var(--r);border-radius:12px;padding:10px;background:#1a0505;animation:pulse 1s infinite}
@keyframes pulse{0%,100%{border-color:var(--r)}50%{border-color:#ff7700}}
a{color:var(--c)}.chaos-active{color:var(--r);font-weight:bold;text-align:center;font-size:14px}
</style></head><body><div class="w"><h1>J.A.R.V.I.S  U L T R A</h1>)HTML";

const char PAGE_CHAT[] PROGMEM = R"HTML(<div class="s" id="status">متصل 🟢 — <a href="/settings">الإعدادات</a></div>
<div class="card"><div id="log"></div></div>
<div class="card"><div class="row"><input id="q" placeholder="احچي ويه جارفس..." autocomplete="off"><button id="sb" onclick="send()">إرسال</button></div></div>
<div class="card" id="chaos-section">
  <div class="chaos-active" id="chaos-label" style="display:none">🔴 CHAOS MODE مفعّل — جارفس يعبث بالأجهزة!</div>
  <div class="row" style="margin-bottom:8px">
    <button class="r" onclick="chaos(true)">😈 CHAOS MODE</button>
    <button class="g" onclick="chaos(false)">😇 إيقاف</button>
  </div>
  <label>الضحايا (أجهزة بلوتوث اكتُشفت):</label>
  <div id="victims" style="font-size:12px;color:#aaa;margin-top:6px;min-height:20px">لا يوجد بعد...</div>
</div>
<div class="card"><label>مشاعر العيون</label><div class="moods">
<button class="g" onclick="mood('happy')">😊</button><button class="g" onclick="mood('surprised')">😮</button><button class="g" onclick="mood('love')">😍</button>
<button class="g" onclick="mood('angry')">😠</button><button class="g" onclick="mood('sad')">😢</button><button class="g" onclick="mood('chaos')">😈</button></div>
<div class="row" style="margin-top:8px"><input id="t" placeholder="Text on screen (English)"><button class="g" onclick="say()">اعرض</button></div></div>
<script>
let seq=-1,busy=false;const log=document.getElementById('log'),q=document.getElementById('q'),sb=document.getElementById('sb');
function add(c,t){const d=document.createElement('div');d.className='m '+c;d.textContent=t;log.appendChild(d);log.scrollTop=1e9;return d}
async function st(){try{const r=await fetch('/api/state');return await r.json()}catch(e){return null}}
async function init(){const s=await st();if(s){seq=s.seq;updateUI(s);}add('j','هلا بيك! شنو تحتاج؟ 👀')}
function updateUI(s){
  document.getElementById('chaos-label').style.display=s.chaos?'block':'none';
  document.getElementById('status').innerHTML=s.chaos?'🔴 CHAOS MODE — <a href="/settings">الإعدادات</a>':'متصل 🟢 — <a href="/settings">الإعدادات</a>';
  if(s.victims&&s.victims.length){
    document.getElementById('victims').innerHTML=s.victims.map(v=>`📡 ${v.name||v.addr} (${v.rssi}dBm)`).join('<br>');
  }
}
async function send(){const t=q.value.trim();if(!t||busy)return;q.value='';add('u',t);busy=true;sb.disabled=true;
const w=add('j','...يفكر 🤔');const r=await fetch('/api/chat',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:'msg='+encodeURIComponent(t)});
if(r.status!=200){w.textContent='مشغول هسه، جرب بعد شوية';busy=false;sb.disabled=false;return}
const start=seq;for(let i=0;i<120;i++){await new Promise(x=>setTimeout(x,700));const s=await st();if(s&&s.seq!=start&&!s.busy){seq=s.seq;updateUI(s);
if(s.error){w.className='m e';w.textContent='خطأ: '+s.error}else w.textContent=s.reply;break}}busy=false;sb.disabled=false;q.focus()}
q.addEventListener('keydown',e=>{if(e.key==='Enter')send()});
function mood(m){fetch('/api/mood?m='+m)}
function say(){const t=document.getElementById('t');fetch('/api/say?t='+encodeURIComponent(t.value));t.value=''}
async function chaos(on){
  await fetch('/api/chaos?on='+(on?'1':'0'));
  const s=await st();if(s)updateUI(s);
}
setInterval(async()=>{const s=await st();if(s)updateUI(s);},3000);
init();</script></div></body></html>)HTML";

String settingsForm(bool setup){
  String h=FPSTR(PAGE_HEAD);
  h+=setup?"<div class='s'>إعداد جارفس ULTRA</div>":"<div class='s'><a href='/'>رجوع للمحادثة</a></div>";
  h+="<form method='POST' action='/save'><div class='card'>";
  h+="<label>شبكة الواي فاي</label>";
  if(setup){
    int n=WiFi.scanComplete();
    h+="<select onchange=\"document.getElementById('ss').value=this.value\"><option value=''>— اختر شبكة —</option>";
    for(int i=0;i<n&&i<20;i++){String s=htmlEscape(WiFi.SSID(i));h+="<option value=\""+s+"\">"+s+" ("+String(WiFi.RSSI(i))+")</option>";}
    h+="</select>";
  }
  h+="<input id='ss' name='ssid' placeholder='اسم الشبكة' value=\""+htmlEscape(cfgSsid)+"\">";
  h+="<input name='pass' type='password' placeholder='"+String(cfgPass.length()?"الباسورد (فارغ = نفس الباسورد)":"باسورد الواي فاي")+"'>";
  h+="</div><div class='card'><label>مفتاح Gemini API — من aistudio.google.com</label>";
  h+="<input name='key' type='password' placeholder='"+String(cfgKey.length()?"محفوظ ✓ (فارغ = نفس المفتاح)":"AIza...")+"'>";
  h+="<label>الموديل</label><input name='model' value=\""+htmlEscape(cfgModel)+"\">";
  h+="<label>اسمك</label><input name='name' value=\""+htmlEscape(cfgName)+"\">";
  h+="<label>IP جهاز CONSOLE (اختياري)</label><input name='console_ip' placeholder='192.168.1.x' value=\""+htmlEscape(cfgConsoleIP)+"\">";
  h+="</div><button style='width:100%'>حفظ وإعادة تشغيل</button></form>";
  if(!setup) h+="<div class='card'><button class='g' style='width:100%' onclick=\"if(confirm('مسح كل الإعدادات؟'))location='/forget'\">مسح كل الإعدادات</button></div>";
  h+="</div></body></html>";
  return h;
}

void handleSave(){
  String s=server.arg("ssid"),p=server.arg("pass"),k=server.arg("key"),m=server.arg("model"),n=server.arg("name"),ci=server.arg("console_ip");
  s.trim();k.trim();m.trim();n.trim();ci.trim();
  if(s.length()) prefs.putString("ssid",s);
  if(p.length()) prefs.putString("pass",p);
  if(k.length()) prefs.putString("key",k);
  if(m.length()) prefs.putString("model",m);
  if(n.length()) prefs.putString("name",n);
  if(ci.length()) prefs.putString("console_ip",ci);
  String h=FPSTR(PAGE_HEAD);
  h+="<div class='card' style='text-align:center'>✅ انحفظ. جارفس يعيد التشغيل...<br><br>بعد دقيقة: <b dir='ltr'>http://jarvis.local</b></div></div></body></html>";
  server.send(200,"text/html; charset=utf-8",h);
  delay(1500);ESP.restart();
}

void setupRoutes(){
  server.on("/",HTTP_GET,[](){
    touch();
    if(apMode){server.send(200,"text/html; charset=utf-8",settingsForm(true));return;}
    String h=FPSTR(PAGE_HEAD);h+=FPSTR(PAGE_CHAT);
    server.send(200,"text/html; charset=utf-8",h);
  });
  server.on("/settings",HTTP_GET,[](){server.send(200,"text/html; charset=utf-8",settingsForm(apMode));});
  server.on("/save",HTTP_POST,handleSave);
  server.on("/forget",HTTP_GET,[](){
    prefs.clear();
    server.send(200,"text/html; charset=utf-8","<meta charset='utf-8'>تم المسح. إعادة تشغيل...");
    delay(1000);ESP.restart();
  });
  server.on("/api/chat",HTTP_POST,[](){
    String msg=server.arg("msg");msg.trim();
    if(!msg.length()){server.send(400,"application/json","{\"ok\":false}");return;}
    bool ok=askAI(msg);
    server.send(ok?200:409,"application/json",ok?"{\"ok\":true}":"{\"ok\":false,\"busy\":true}");
  });
  server.on("/api/state",HTTP_GET,[](){
    JsonDocument d;
    xSemaphoreTake(aiLock,portMAX_DELAY);
    d["busy"]=(bool)aiBusy;d["seq"]=aiSeq;d["reply"]=aiLastReply;d["screen"]=aiLastScreen;d["error"]=aiError;
    xSemaphoreGive(aiLock);
    d["mood"]=MOOD_NAMES[mood];d["time"]=clockStr();d["sleeping"]=isSleeping();d["chaos"]=chaosMode;
    // BT victims
    JsonArray va=d["victims"].to<JsonArray>();
    for(int i=0;i<victimCount;i++){JsonObject v=va.add<JsonObject>();v["name"]=victims[i].name;v["addr"]=victims[i].addr;v["rssi"]=victims[i].rssi;}
    String o;serializeJson(d,o);
    server.send(200,"application/json",o);
  });
  server.on("/api/mood",HTTP_GET,[](){touch();setMood(moodFromName(server.arg("m")),20000);server.send(200,"application/json","{\"ok\":true}");});
  server.on("/api/say",HTTP_GET,[](){touch();String t=asciiOnly(server.arg("t"));if(t.length()) showBubble(t,12000);server.send(200,"application/json","{\"ok\":true}");});
  server.on("/api/chaos",HTTP_GET,[](){
    touch();
    bool on=server.arg("on")=="1";
    if(on&&!chaosMode) startChaos();
    else if(!on&&chaosMode) stopChaos();
    server.send(200,"application/json","{\"ok\":true}");
  });
  server.onNotFound([](){
    if(apMode){server.sendHeader("Location","http://192.168.4.1/",true);server.send(302,"text/plain","");}
    else server.send(404,"text/plain","Not found");
  });
}

// ─── WiFi ─────────────────────────────────────────────────────
void startAP(){
  apMode=true;
  WiFi.mode(WIFI_AP_STA);WiFi.scanNetworks(true);
  WiFi.softAP("Jarvis-Setup");delay(200);
  dns.start(53,"*",WiFi.softAPIP());
  setMood(M_SURPRISED);
}

bool connectSTA(){
  WiFi.mode(WIFI_STA);WiFi.setHostname("jarvis");
  WiFi.begin(cfgSsid.c_str(),cfgPass.c_str());
  uint32_t t0=millis();
  while(WiFi.status()!=WL_CONNECTED&&millis()-t0<20000){
    tLookX=20*sin(millis()/300.0);
    gfx->fillScreen(C_BG);drawEyes(52,0.7);
    gfx->setTextSize(1);gfx->setTextColor(C_DIM);
    gfx->setCursor(8,112);gfx->print("Connecting to ");gfx->setTextColor(C_WHITE);gfx->print(cfgSsid);
    gfx->flush();delay(30);
  }
  return WiFi.status()==WL_CONNECTED;
}

// ─── Buttons ──────────────────────────────────────────────────
Btn bL{BTN_L},bR{BTN_R};
bool bothDown=false;uint32_t bothT0=0;bool bothFired=false;

const char *FACT_PROMPTS[]={
  "Tell me one mind-blowing true science fact.",
  "Tell me one surprising fact about Baghdad or ancient Mesopotamia.",
  "Tell me one amazing fact about space that most people don't know.",
  "Give me a clever life insight in one sentence.",
};

void onShort(bool left){
  bool wasSleeping=isSleeping();touch();infoUntil=0;
  if(left){
    setMood(M_HAPPY,5000);
    if(wasSleeping) showBubble("Awake! Hello "+asciiOnly(cfgName.length()?cfgName:String("Jka")),4000);
    else{const char *g[]={"Hello ","At your service, ","Ready, ","Standing by, "};showBubble(String(g[random(4)])+asciiOnly(cfgName.length()?cfgName:String("Jka")),4000);}
  } else {
    setMood((Mood)((mood+1)%M_COUNT),15000);
  }
}
void onLong(bool left){
  touch();
  if(left){if(!askAI(FACT_PROMPTS[random(4)])) showBubble(apMode?"Setup WiFi first":"Thinking already...",3000);}
  else{infoUntil=millis()+8000;}
}

void pollBtn(Btn &b,bool left){
  bool pressed=digitalRead(b.pin)==LOW;
  uint32_t now=millis();
  if(pressed&&!b.down){b.down=true;b.t0=now;b.longDone=false;}
  else if(pressed&&b.down&&!b.longDone&&now-b.t0>900){b.longDone=true;onLong(left);}
  else if(!pressed&&b.down){b.down=false;if(!b.longDone&&now-b.t0>30) onShort(left);}
}

void pollBoth(){
  bool l=digitalRead(BTN_L)==LOW,r=digitalRead(BTN_R)==LOW;
  uint32_t now=millis();
  if(l&&r&&!bothDown){bothDown=true;bothT0=now;bothFired=false;}
  else if(l&&r&&bothDown&&!bothFired&&now-bothT0>3000){
    bothFired=true;
    if(chaosMode) stopChaos();
    else startChaos();
  }
  if((!l||!r)&&bothDown){bothDown=false;}
}

// ─── Setup / Loop ─────────────────────────────────────────────
void setup(){
  Serial.begin(115200);
  pinMode(PIN_BL,OUTPUT);digitalWrite(PIN_BL,HIGH);
  pinMode(BTN_L,INPUT_PULLUP);
  pinMode(BTN_R,INPUT);
  randomSeed(esp_random());

  gfx->begin();gfx->fillScreen(C_BG);gfx->flush();

  prefs.begin("jarvis",false);
  if(digitalRead(BTN_L)==LOW&&digitalRead(BTN_R)==LOW){
    prefs.clear();
    gfx->setTextColor(C_ACC);gfx->setTextSize(2);gfx->setCursor(20,55);gfx->print("Settings reset");
    gfx->flush();delay(1500);
  }
  cfgSsid      =prefs.getString("ssid","");
  cfgPass      =prefs.getString("pass","");
  cfgKey       =prefs.getString("key","");
  cfgModel     =prefs.getString("model","gemini-2.5-flash");
  cfgName      =prefs.getString("name","Jka");
  cfgConsoleIP =prefs.getString("console_ip","");

  memLoad();

  aiLock=xSemaphoreCreateMutex();
  xTaskCreatePinnedToCore(aiTask,"ai",16384,nullptr,1,nullptr,0);

  bootAnimation();touch();

  if(cfgSsid.length()&&connectSTA()){
    apMode=false;
    configTzTime("<+03>-3","pool.ntp.org","time.google.com");
    MDNS.begin("jarvis");MDNS.addService("http","tcp",80);
    setMood(M_HAPPY,4000);
    showBubble(cfgKey.length()?"ULTRA online. jarvis.local":"Add AI key: jarvis.local/settings",7000);
  } else {
    startAP();
  }

  setupRoutes();server.begin();
}

uint32_t lastFrame=0,lastWifiCheck=0;

void loop(){
  if(apMode) dns.processNextRequest();
  server.handleClient();
  pollBoth();
  pollBtn(bL,true);
  pollBtn(bR,false);

  uint32_t now=millis();
  if(moodUntil&&now>moodUntil){mood=M_NORMAL;moodUntil=0;}
  if(!apMode&&now-lastWifiCheck>10000){lastWifiCheck=now;if(WiFi.status()!=WL_CONNECTED)WiFi.reconnect();}
  if(chaosMode) chaosTick();
  if(now-lastFrame>=33){lastFrame=now;render();}
}
