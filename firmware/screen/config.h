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

// Screen colours (picked in the app). Solid backgrounds keep the screen calm and the text smooth.
struct Palette {
  const char *id;
  uint32_t bg, card, ink, mute, accent, onAccent;
};
static const Palette PALETTES[] = {
  {"ink",    0x15151A, 0x24242C, 0xF4F4F6, 0x9A9AA8, 0x7BD88F, 0x10241A},
  {"night",  0x101B33, 0x1C2A4A, 0xEEF2FF, 0x93A0C2, 0x8FD0FF, 0x0B1A2E},
  {"plum",   0x2A1830, 0x3B2544, 0xFBF0FF, 0xB79CC2, 0xFFB86B, 0x2A1830},
  {"forest", 0x14302A, 0x1F443B, 0xEFFAF4, 0x95BFAE, 0xF4D35E, 0x14302A},
  {"sand",   0xF4EEE3, 0xE6DCCB, 0x2B2620, 0x7C7264, 0x2F6FB0, 0xFFFFFF},
  {"blush",  0xF8E4E8, 0xEFCFD6, 0x45202C, 0x8F6470, 0xB8325B, 0xFFFFFF},
};
static const int PALETTE_COUNT = sizeof(PALETTES) / sizeof(PALETTES[0]);

static const char *REACTIONS[6] = {"heart", "hug", "smile", "star", "sun", "moon"};
static const char *REACTION_LABELS[6] = {"Heart", "Hug", "Smile", "Star", "Good morning", "Good night"};

#define LED_ON_COLOR 0x21C46B
