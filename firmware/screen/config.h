// Pins, colours and sizes. Everything the rest of the code agrees on.
#pragma once
#include <Arduino.h>

// ---- Pins (as wired in the box) ----
#define TFT_SCK    18
#define TFT_MOSI   23
#define TFT_MISO   19
#define TFT_CS      5
#define TFT_DC      2
#define TFT_RST     4
#define T_CLK      14
#define T_DIN      13
#define T_DO       35
#define T_CS       33
#define T_IRQ      34
#define I2S_BCLK   26
#define I2S_LRC    25
#define I2S_DIN    22
#define BTN_BLACK  21
#define BTN_GREEN  15
#define LED_GREEN  17
#define ENC_CLK    32
#define ENC_DT     27
#define ENC_SW     16

// ---- Screen ----
#define SCREEN_W   320
#define SCREEN_H   240
#define ROTATION   3          // the display is mounted upside down

// Touch calibration (measured earlier with the 3-point test)
#define TOUCH_SWAP_AXES false
#define TOUCH_AX   0.08864f
#define TOUCH_BX  -21.57f
#define TOUCH_AY   0.06932f
#define TOUCH_BY  -24.64f
#define TOUCH_MIN_PRESSURE 150

// ---- Limits ----
#define MAX_UNREAD        10
#define MAX_HISTORY       40
#define VIEW_MAX_POINTS   4000   // drawings from the phone (same limit as the app)
#define VIEW_MAX_STROKES  400
#define EDIT_MAX_POINTS   2000   // drawings made on the screen
#define EDIT_MAX_STROKES  200
#define SYNC_EVERY_MS     3500

// ---- Colours ----
static inline uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b) {
  return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
}
static inline uint16_t hex565(uint32_t hex) { return rgb565(hex >> 16, (hex >> 8) & 0xFF, hex & 0xFF); }

// Blend two 0xRRGGBB colours, t = 0..255 (0 = a, 255 = b)
static inline uint32_t mixHex(uint32_t a, uint32_t b, int t) {
  int r = ((a >> 16) & 0xFF) + ((((int)((b >> 16) & 0xFF)) - (int)((a >> 16) & 0xFF)) * t) / 255;
  int g = ((a >> 8) & 0xFF) + ((((int)((b >> 8) & 0xFF)) - (int)((a >> 8) & 0xFF)) * t) / 255;
  int bl = (a & 0xFF) + ((((int)(b & 0xFF)) - (int)(a & 0xFF)) * t) / 255;
  return ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)bl;
}

// Same as web/src/lib/types.ts
#define DRAW_BG 0x16161A
static const uint32_t PEN_COLORS[8] = {0xFFFFFF, 0xFF4D4D, 0xFFA62B, 0xFFE14D, 0x3DDC84, 0x4DA3FF, 0x9B7BFF, 0xFF7AC8};
static const uint8_t PEN_WIDTHS[4] = {2, 4, 7, 12};

struct Wallpaper {
  const char *id;
  uint32_t top, bottom, ink, accent;
  bool light;
};
static const Wallpaper WALLPAPERS[] = {
  {"dusk",  0x2B1D4A, 0xE0795A, 0xFFFFFF, 0xFFD28A, false},
  {"night", 0x0B1026, 0x24346B, 0xEEF1FF, 0x8FD0FF, false},
  {"sea",   0x0D3B4F, 0x2A9D8F, 0xF1FAEE, 0xE9F5DB, false},
  {"mint",  0xE3F6E8, 0x95D5B2, 0x1B4332, 0x2D6A4F, true},
  {"paper", 0xFBF7EF, 0xEADFCB, 0x2B2620, 0x3A6EA5, true},
  {"rose",  0xFFE3EA, 0xF4A3B8, 0x4A1D2C, 0xB8325B, true},
};
static const int WALLPAPER_COUNT = sizeof(WALLPAPERS) / sizeof(WALLPAPERS[0]);

static const char *REACTIONS[6] = {"heart", "hug", "smile", "star", "sun", "moon"};
static const char *REACTION_LABELS[6] = {"Heart", "Hug", "Smile", "Star", "Good morning", "Good night"};

#define LED_ON_COLOR 0x21C46B
