# JARVIS PRIME — Master Development Brief
> **Claude Code: اقرأ هذا الملف كامل قبل أي شي. هذا مشروع حقيقي يعمل الحين على جهاز حقيقي.**

---

## 🎯 نظرة عامة

JARVIS هو نظام ذكاء اصطناعي شخصي موزّع على جهازين:

| الجهاز | الاسم | الشريحة | الشاشة | الدور |
|--------|-------|---------|-------|------|
| **LilyGO T-Display** | **JARVIS PRIME** | ESP32-D0WDQ6 (dual-core LX6, 240MHz) | ST7789 IPS 240×135 | الوكيل الرئيسي — AI + WiFi Scanner + BLE + MQTT |
| **CYD (Cheap Yellow Display)** | **JARVIS CONSOLE** | ESP32-D0WDQ6 (revision 1) | ILI9341 320×240 + XPT2046 Touch | شاشة تحكم — واجهة + أوامر لـ PRIME |

**المالك:** Jka — مبرمج في بغداد، العراق  
**GitHub:** `github.com/Jka313/jarvis-prime`  
**الفرع الرئيسي:** `main`

---

## ✅ ما يعمل الآن (بعد إصلاح طويل)

- ✅ **الشاشة تعمل** — تم إصلاح offsets الـ ST7789 (rotation=1 → col=40,row=53)
- ✅ **Build يعمل** — GitHub Actions ينبني بنجاح (ESP32 مو S3)
- ✅ **العيون المتحركة** — animation جميل على الشاشة
- ✅ **BLE Spam** — Apple/Android/Windows devices
- ✅ **WiFi Scanner**
- ✅ **MQTT** مع HiveMQ Cloud
- ✅ **Captive Portal** لإدخال WiFi credentials
- ✅ **10 مشاعر (Moods)** للعيون
- ✅ **Gemini AI** (يحتاج GEMINI_KEY secret في GitHub)
- ✅ **واجهة ويب** على jarvis.local

---

## 🔧 تفاصيل Hardware الحرجة (لا تغيرها!)

### PRIME — T-Display (ESP32-D0WDQ6)
```cpp
// الـ pins الصحيحة (تم التحقق منها)
#define PIN_BL  4      // Backlight
#define BTN_L   0      // Left button (INPUT_PULLUP)
#define BTN_R   35     // Right button (INPUT)
#define SCR_W   240
#define SCR_H   135

// SPI Display
Arduino_DataBus *bus = new Arduino_ESP32SPI(16, 5, 18, 19, GFX_NOT_DEFINED);
//                                           DC  CS SCK MOSI  MISO
Arduino_GFX *panel = new Arduino_ST7789(bus, 23, 1, true, 135, 240, 40, 53, 40, 52);
//                                       RST  rot IPS   W    H  col1 row1 col2 row2
Arduino_Canvas *gfx = new Arduino_Canvas(240, 135, panel);

// FQBN للبناء
// esp32:esp32:esp32:PartitionScheme=huge_app
```

**⚠️ تحذيرات مهمة:**
- **FQBN لازم `esp32:esp32:esp32`** مو `esp32s3` — الجهاز ESP32 عادي!
- **الـ offsets** `40,53,40,52` للـ rotation=1 — لو غيرتها الشاشة تصير سوداء
- **Backlight يشتغل بعد** `gfx->begin()` مو قبله
- **Baudrate 115200** للـ Serial — 921600 تسبب أخطاء

### CONSOLE — CYD (ESP32-D0WDQ6 rev1)
```cpp
// ILI9341 + XPT2046 Touch
// FQBN: esp32:esp32:esp32:PartitionScheme=huge_app
// Flash addresses: 0x1000 / 0x8000 / 0x10000
```

---

## 🔐 أمان API Keys (مهم جداً!)

```cpp
// في الكود — دائماً فارغ:
#define DEFAULT_GEMINI_KEY ""

// GitHub Actions يحقن الـ key وقت البناء:
sed -i 's|#define DEFAULT_GEMINI_KEY ".*"|#define DEFAULT_GEMINI_KEY "${GEMINI_KEY}"|g' Jarvis.ino

// GitHub Secret اسمه: GEMINI_KEY
// قيمته: [محفوظ في GitHub Secrets فقط — لا تكتبه في أي ملف]
// ⛔ لا تحط الـ key في الكود أبداً!
```

---

## 📡 بروتوكول الاتصال بين PRIME و CONSOLE

```
MQTT Broker: broker.hivemq.com:1883
Topics:
  jarvis/cmd    → PRIME يستقبل أوامر من CONSOLE
  jarvis/state  → PRIME ينشر حالته
  jarvis/reply  → PRIME ينشر ردود AI
  jarvis/event  → أحداث (chaos, BLE victims, الخ)
```

---

## 🚀 المزايا المطلوب تطويرها (بالأولوية)

### 1. 🧠 ذاكرة طويلة المدى محسّنة
- الحالي: 50 رسالة في NVS
- المطلوب:
  - ضغط الذاكرة القديمة (summarization) عند امتلاء NVS
  - فصل الذاكرة لأنواع: أوامر / محادثات / أحداث BLE / إحصائيات
  - export/import الذاكرة عبر واجهة الويب

### 2. 👁️ تحسين انيميشن العيون
- الحالي: 10 مشاعر أساسية
- المطلوب:
  - انيميشن ناعمة أكثر (easing functions)
  - عيون تتبع "الصوت" (تتحرك مع الكلام عبر Serial/MQTT)
  - وميض عشوائي أكثر طبيعية
  - تعبير مختلط (مثلاً: سعيد + متعب)
  - انيميشن عند استقبال رسالة (العيون تكبر)

### 3. 📊 CHAOS ANALYTICS v2
- الحالي: إحصائيات بسيطة
- المطلوب:
  - تتبع الأجهزة المكتشفة مع timestamps
  - رسم بياني (bar chart ASCII) على الشاشة
  - تصدير قائمة الضحايا عبر MQTT للـ CONSOLE
  - فلترة حسب نوع الجهاز (Apple/Android/Windows)
  - vendor lookup من MAC address prefix

### 4. 🌐 واجهة ويب محسّنة (jarvis.local)
- الحالي: dark mode + live updates
- المطلوب:
  - صفحة Chat تفاعلية مع JARVIS (مثل ChatGPT)
  - صفحة BLE Victims مع خريطة (MAC, vendor, وقت الاكتشاف)
  - صفحة WiFi Networks مع قوة الإشارة
  - صفحة Memory — عرض وتعديل الذاكرة
  - صفحة Settings موسّعة
  - WebSocket بدل polling
  - تعمل على موبايل (responsive)

### 5. 🔗 CONSOLE Integration محسّنة
- الحالي: MQTT أساسي
- المطلوب:
  - CONSOLE يعرض قائمة BLE victims من PRIME
  - CONSOLE يقدر يرسل أوامر نصية لـ AI
  - CONSOLE يعرض رد AI على شاشته
  - CONSOLE يعرض WiFi networks المكتشفة
  - Bidirectional sync للإعدادات
  - CONSOLE يتحكم في مود PRIME (مشاعر)

### 6. 🔊 صوت (اختياري — للمستقبل)
- I2S buzzer للنغمات عند الأحداث
- نغمة عند استقبال رسالة
- نغمة عند اكتشاف جهاز BLE جديد

### 7. 🔋 إدارة الطاقة
- Deep sleep ذكي (يصحى بزر أو BLE event)
- عرض عمر البطارية على الشاشة (لو متوصّل)
- تخفيض إضاءة الشاشة بعد X ثوان

### 8. 🛡️ أمان محسّن
- تشفير MQTT (TLS)
- PIN لصفحة الإعدادات
- Whitelist للـ BLE devices

### 9. 🌤️ مزايا ذكية
- **الطقس:** Fetch من wttr.in بدون API key
- **الوقت:** NTP مع توقيت بغداد UTC+3
- **تذكيرات:** تُضبط عبر واجهة الويب وتُعرض على الشاشة
- **RSS News:** اخبار من RSS feed عربي
- **QR Code:** توليد QR على الشاشة لمشاركة الـ WiFi مثلاً

### 10. 🎮 وضع الألعاب
- لعبة بسيطة (Snake? Pong?) بالزرين
- Easter eggs مخفية

---

## 🏗️ هيكل الكود الحالي

```
jarvis-prime/
├── Jarvis.ino          ← PRIME firmware (~3500 سطر)
├── Jarvis/
│   └── Jarvis.ino      ← نسخة ثانية للبناء
├── Console/
│   └── Console.ino     ← CONSOLE firmware
└── .github/
    └── workflows/
        └── build.yml   ← CI/CD بناء كلا الجهازين
```

---

## 📚 المكتبات المستخدمة

### PRIME
```
GFX Library for Arduino (moononournation/Arduino_GFX)
NimBLE-Arduino @ 2.6.0
ArduinoJson @ 7.3.1
PubSubClient (MQTT)
WiFi, WebServer, DNSServer (built-in ESP32)
```

### CONSOLE
```
TFT_eSPI (للـ ILI9341)
XPT2046_Touchscreen
ArduinoJson
PubSubClient
```

---

## ⚙️ GitHub Actions Workflow

```yaml
# build.yml — ينبني تلقائياً عند كل push
# PRIME FQBN: esp32:esp32:esp32:PartitionScheme=huge_app
# CONSOLE FQBN: esp32:esp32:esp32:PartitionScheme=huge_app

# Artifacts:
#   jarvis-prime-firmware-v4  (bootloader + partitions + main)
#   jarvis-console-firmware-v2

# Flash addresses:
#   PRIME:   bootloader=0x1000, partitions=0x8000, main=0x10000
#   CONSOLE: bootloader=0x1000, partitions=0x8000, main=0x10000
```

---

## 🐛 مشاكل تم حلّها (لا تعود لها!)

| المشكلة | السبب | الحل |
|---------|-------|------|
| شاشة سوداء | FQBN غلط (esp32s3 بدل esp32) | تغيير FQBN |
| شاشة سوداء | Offsets غلط (52,40 بدل 40,53) | تصحيح offsets |
| شاشة سوداء | Backlight قبل begin() | نقل BL HIGH بعد flush() |
| Serial يقطع | Baudrate 921600 | استخدام 115200 |
| Addresses تتغير | ESP Tool auto-reset | JavaScript injection |

---

## 🎯 الهدف النهائي

**JARVIS يكون:**
- مستحيل يتغلب عليه أي شخص آخر
- كامل المزايا: AI + BLE + WiFi + Analytics + Memory
- واجهة ويب احترافية تعمل على موبايل
- CONSOLE وPRIME يعملان كفريق واحد متكامل
- كود نظيف، موثّق، قابل للتوسع

---

## 📋 تعليمات لـ Claude Code

1. **ابدأ بقراءة `Jarvis.ino` و `Console.ino` كاملاً**
2. **لا تغير الـ hardware pins أبداً**
3. **لا تغير الـ FQBN**
4. **لا تحط API key في الكود**
5. **بعد كل تعديل:** `git add`, `git commit`, `git push` → GitHub Actions يبني تلقائياً
6. **ابدأ بالمزايا بالترتيب المكتوب** (أولوية عالية أولاً)
7. **كل ميزة جديدة:** اختبرها بالبناء أولاً قبل الميزة التالية
8. **الكود بالعربي في التعليقات** (التعليقات العربية موجودة في الكود الأصلي)
9. **اشتغل على فرع جديد** لكل feature كبيرة
10. **رسالة الـ commit بالعربي والإنجليزي**

---

*آخر تحديث: 2026-12-03 | بواسطة: Claude Sonnet 4.6*
*الجهاز يعمل ✅ | الشاشة تعمل ✅ | Build يعمل ✅*
