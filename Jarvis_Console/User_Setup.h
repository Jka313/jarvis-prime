// ================================================================
//  TFT_eSPI User Setup — CYD (Cheap Yellow Display) 2.4" ESP32
//  ILI9341 320×240  |  XPT2046 Touch
// ================================================================

#define USER_SETUP_INFO "CYD 2.4 ILI9341"

// ─── Driver ──────────────────────────────────────────────────
#define ILI9341_DRIVER

// ─── TFT Pins ─────────────────────────────────────────────────
#define TFT_MISO 12
#define TFT_MOSI 13
#define TFT_SCLK 14
#define TFT_CS   15
#define TFT_DC    2
#define TFT_RST  -1   // tied to ESP32 EN pin

// ─── Backlight ────────────────────────────────────────────────
#define TFT_BL   21
#define TFT_BACKLIGHT_ON HIGH

// ─── Touch (XPT2046) ──────────────────────────────────────────
#define TOUCH_CS 33   // XPT2046 CS pin on CYD

// ─── SPI Speed ────────────────────────────────────────────────
#define SPI_FREQUENCY       55000000
#define SPI_READ_FREQUENCY   5000000
#define SPI_TOUCH_FREQUENCY   2500000

// ─── Fonts ────────────────────────────────────────────────────
#define LOAD_GLCD   // Font 1
#define LOAD_FONT2  // Font 2
#define LOAD_FONT4  // Font 4
#define LOAD_FONT6  // Font 6
#define LOAD_FONT7  // Font 7
#define LOAD_FONT8  // Font 8
#define LOAD_GFXFF  // FreeFont
#define SMOOTH_FONT
