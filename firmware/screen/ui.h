// Drawing helpers: the display, colours, smooth text and icons.
#pragma once
#include <Arduino_GFX_Library.h>
#include "config.h"
#include "fonts.h"

Arduino_DataBus *bus = new Arduino_ESP32SPI(TFT_DC, TFT_CS, TFT_SCK, TFT_MOSI, TFT_MISO, VSPI);
Arduino_GFX *gfx = new Arduino_ILI9341(bus, TFT_RST, ROTATION);

// The clock is drawn off-screen first and copied in one go, so it never flickers
#define CLOCK_X 40
#define CLOCK_Y 44
#define CLOCK_W 240
#define CLOCK_H 58
Arduino_Canvas *clockCanvas = nullptr;

// ---- Theme ----
struct Theme {
  uint16_t bg, card, ink, mute, accent, onAccent, line;
  bool light;
};
Theme theme;

void applyTheme(int index, bool dim) {
  const Palette &p = PALETTES[constrain(index, 0, PALETTE_COUNT - 1)];
  uint32_t bg = p.bg, card = p.card, ink = p.ink, mute = p.mute, accent = p.accent, on = p.onAccent;
  bool light = (((bg >> 16) & 0xFF) + ((bg >> 8) & 0xFF) + (bg & 0xFF)) > 384;
  if (dim) {   // quiet hours: always a dark, soft version
    if (light) { bg = 0x17150F; card = 0x26231C; ink = 0xBDB6AA; mute = 0x7A7468; on = 0x17150F; }
    else { ink = mixHex(ink, bg, 90); mute = mixHex(mute, bg, 80); }
    accent = mixHex(accent, bg, 90);
    light = false;
  }
  theme.bg = hex565(bg);
  theme.card = hex565(card);
  theme.ink = hex565(ink);
  theme.mute = hex565(mute);
  theme.accent = hex565(accent);
  theme.onAccent = hex565(on);
  theme.line = hex565(mixHex(bg, ink, 40));
  theme.light = light;
}

// ---- Smooth text (fonts.h: 4-bit anti-aliased Rubik) ----
// Letters are blended with the colour behind them, so every text call says what that colour is.
#define TEXT_BUF_W 320
#define TEXT_BUF_H 30
uint16_t textBuf[TEXT_BUF_W * TEXT_BUF_H];

static uint32_t nextCodepoint(const char *&p) {
  uint8_t c = *p++;
  if (c < 0x80) return c;
  if ((c & 0xE0) == 0xC0 && *p) { uint32_t cp = ((c & 0x1F) << 6) | (*p++ & 0x3F); return cp; }
  if ((c & 0xF0) == 0xE0 && p[0] && p[1]) { uint32_t cp = ((c & 0x0F) << 12) | ((p[0] & 0x3F) << 6) | (p[1] & 0x3F); p += 2; return cp; }
  if ((c & 0xF8) == 0xF0 && p[0] && p[1] && p[2]) { p += 3; return '?'; }
  return '?';
}

static const AAGlyph *findGlyph(const AAFont *f, uint32_t cp) {
  int lo = 0, hi = f->count - 1;
  while (lo <= hi) {
    int mid = (lo + hi) / 2;
    uint16_t c = f->glyphs[mid].cp;
    if (c == cp) return &f->glyphs[mid];
    if (c < cp) lo = mid + 1; else hi = mid - 1;
  }
  return nullptr;
}

int textWidth(const AAFont *f, const String &s) {
  int w = 0;
  const char *p = s.c_str();
  while (*p) {
    const AAGlyph *g = findGlyph(f, nextCodepoint(p));
    if (g) w += g->adv;
  }
  return w;
}

static inline uint16_t blend565(uint16_t bg, uint16_t fg, int a) {   // a = 0..15
  if (a <= 0) return bg;
  if (a >= 15) return fg;
  int r = ((bg >> 11) * (15 - a) + (fg >> 11) * a) / 15;
  int g = (((bg >> 5) & 0x3F) * (15 - a) + ((fg >> 5) & 0x3F) * a) / 15;
  int b = ((bg & 0x1F) * (15 - a) + (fg & 0x1F) * a) / 15;
  return (r << 11) | (g << 5) | b;
}

// Blends text into a buffer of bw x bh pixels; (x, baseline) are buffer coordinates
void blendText(uint16_t *buf, int bw, int bh, const AAFont *f, int x, int baseline, const String &s, uint16_t fg) {
  const char *p = s.c_str();
  while (*p) {
    const AAGlyph *g = findGlyph(f, nextCodepoint(p));
    if (!g) continue;
    const uint8_t *bits = f->bmp + g->off;
    for (int yy = 0; yy < g->h; yy++) {
      int by = baseline + g->yo + yy;
      if (by < 0 || by >= bh) continue;
      for (int xx = 0; xx < g->w; xx++) {
        int bx = x + g->xo + xx;
        if (bx < 0 || bx >= bw) continue;
        int i = yy * g->w + xx;
        int a = (i & 1) ? (bits[i >> 1] & 0x0F) : (bits[i >> 1] >> 4);
        if (a) buf[by * bw + bx] = blend565(buf[by * bw + bx], fg, a);
      }
    }
    x += g->adv;
  }
}

// Draws text with its left end at x and its baseline at y, on a solid bg colour
void textAt(Arduino_GFX *g, const AAFont *f, int x, int y, const String &s, uint16_t fg, uint16_t bg) {
  if (x < 0) x = 0;
  int w = min(textWidth(f, s) + 2, min(TEXT_BUF_W, SCREEN_W - x));
  int h = min((int)f->ascent + f->descent, TEXT_BUF_H);
  if (w <= 2) return;
  for (int i = 0; i < w * h; i++) textBuf[i] = bg;
  blendText(textBuf, w, h, f, 0, f->ascent, s, fg);   // letters past w are clipped
  g->draw16bitRGBBitmap(x, y - f->ascent, textBuf, w, h);
}

void textCenter(Arduino_GFX *g, const AAFont *f, int cx, int y, const String &s, uint16_t fg, uint16_t bg) {
  textAt(g, f, cx - textWidth(f, s) / 2, y, s, fg, bg);
}

void textRight(Arduino_GFX *g, const AAFont *f, int right, int y, const String &s, uint16_t fg, uint16_t bg) {
  textAt(g, f, right - textWidth(f, s), y, s, fg, bg);
}

// Keeps only letters the fonts have; turns the rest into close matches or drops them
String cleanText(const char *s) {
  String o;
  const char *p = s;
  while (*p) {
    const char *start = p;
    uint32_t cp = nextCodepoint(p);
    switch (cp) {
      case '\t': o += ' '; continue;
      case 0x15F: o += "ș"; continue;
      case 0x163: o += "ț"; continue;
      case 0x15E: o += "Ș"; continue;
      case 0x162: o += "Ț"; continue;
      case 0x201E: case 0x201C: case 0x201D: o += '"'; continue;
      case 0x2018: case 0x2019: o += '\''; continue;
      case 0x2013: case 0x2014: o += '-'; continue;
      case 0x2026: o += "..."; continue;
      case 0x2764: o += "<3"; continue;
    }
    if (cp == '\n' || findGlyph(F_TEXT, cp)) {
      while (start < p) o += *start++;
    }
  }
  return o;
}

static bool isContinuation(char c) { return ((uint8_t)c & 0xC0) == 0x80; }

// Shortens text to fit maxW pixels, adding "..."
String fitText(const AAFont *f, String s, int maxW) {
  s.replace("\n", " ");
  if (textWidth(f, s) <= maxW) return s;
  while (s.length() > 0) {
    int cut = s.length() - 1;
    while (cut > 0 && isContinuation(s[cut])) cut--;
    s.remove(cut);
    s.trim();
    if (textWidth(f, s + "...") <= maxW) return s + "...";
  }
  return "...";
}

// Splits text into lines no wider than maxW (cuts a word only if it is longer than a line)
int wrapText(const AAFont *f, const String &text, int maxW, String *lines, int maxLines) {
  int n = 0;
  int start = 0, L = text.length();
  while (start <= L && n < maxLines) {
    int nl = text.indexOf('\n', start);
    int end = nl < 0 ? L : nl;
    String para = text.substring(start, end);
    start = end + 1;
    String line;
    int i = 0;
    while (i < (int)para.length() && n < maxLines) {
      int sp = para.indexOf(' ', i);
      if (sp < 0) sp = para.length();
      String word = para.substring(i, sp);
      String candidate = line.length() ? line + " " + word : word;
      if (textWidth(f, candidate) <= maxW) {
        line = candidate;
      } else if (line.length()) {
        lines[n++] = line;
        line = word;
      } else {
        String part;
        for (int k = 0; k < (int)word.length(); k++) {
          String next = part + word[k];
          if (!isContinuation(word[k]) && textWidth(f, next) > maxW && part.length()) {
            if (n < maxLines) lines[n++] = part;
            part = String(word[k]);
          } else {
            part = next;
          }
        }
        line = part;
      }
      i = sp + 1;
    }
    if (n < maxLines) lines[n++] = line;
    if (nl < 0) break;
  }
  return n;
}

// ---- Shapes ----
void pill(Arduino_GFX *g, int x, int y, int w, int h, uint16_t fill) { g->fillRoundRect(x, y, w, h, h / 2, fill); }

// A rounded button with centred text
void button(Arduino_GFX *g, int x, int y, int w, int h, const String &label, bool strong) {
  uint16_t fill = strong ? theme.accent : theme.card;
  pill(g, x, y, w, h, fill);
  textCenter(g, F_BOLD, x + w / 2, y + h / 2 + 5, label, strong ? theme.onAccent : theme.ink, fill);
}

void thickLine(Arduino_GFX *g, int x0, int y0, int x1, int y1, int w, uint16_t c) {
  if (w <= 2) {
    g->drawLine(x0, y0, x1, y1, c);
    if (w == 2) g->drawLine(x0 + 1, y0, x1 + 1, y1, c);
    return;
  }
  int r = w / 2;
  float dx = x1 - x0, dy = y1 - y0;
  float len = sqrtf(dx * dx + dy * dy);
  int steps = max(1, (int)(len / max(1.0f, r * 0.6f)));
  for (int i = 0; i <= steps; i++) g->fillCircle(x0 + dx * i / steps, y0 + dy * i / steps, r, c);
}

// ---- Reactions (same shapes as web/src/components/ReactionIcon.tsx) ----
void heartShape(Arduino_GFX *g, float cx, float cy, float r, uint16_t c) {
  g->fillCircle(cx - r * 0.95f, cy - r * 0.3f, r, c);
  g->fillCircle(cx + r * 0.95f, cy - r * 0.3f, r, c);
  g->fillTriangle(cx - r * 1.92f, cy, cx + r * 1.92f, cy, cx, cy + r * 2.1f, c);
}

// size = width in pixels; bg = colour behind it (used to cut the moon)
void drawReaction(Arduino_GFX *g, const char *id, int cx, int cy, int size, uint16_t bg) {
  float s = size / 64.0f;
  float x0 = cx - 32 * s, y0 = cy - 32 * s;
#define P(v) ((v) * s)
  if (!strcmp(id, "heart")) {
    heartShape(g, x0 + P(32), y0 + P(30), P(12), hex565(0xFF4D6D));
  } else if (!strcmp(id, "hug")) {
    heartShape(g, x0 + P(24), y0 + P(28), P(9), hex565(0xFF7AC8));
    heartShape(g, x0 + P(40), y0 + P(36), P(9), hex565(0xFF4D6D));
  } else if (!strcmp(id, "smile")) {
    uint16_t dark = hex565(0x3A2A00);
    g->fillCircle(x0 + P(32), y0 + P(32), P(24), hex565(0xFFD23F));
    g->fillCircle(x0 + P(24), y0 + P(27), max(1.0f, P(3.5f)), dark);
    g->fillCircle(x0 + P(40), y0 + P(27), max(1.0f, P(3.5f)), dark);
    for (int i = 0; i <= 12; i++) {
      float a = PI * (0.2f + 0.6f * i / 12);
      g->fillCircle(x0 + P(32) + cosf(a) * P(12), y0 + P(34) + sinf(a) * P(10), max(1.0f, P(2)), dark);
    }
  } else if (!strcmp(id, "star")) {
    uint16_t c = hex565(0xFFD23F);
    float px[10], py[10];
    for (int i = 0; i < 10; i++) {
      float rad = (i % 2) ? P(11) : P(26);
      float a = -PI / 2 + i * PI / 5;
      px[i] = x0 + P(32) + cosf(a) * rad;
      py[i] = y0 + P(33) + sinf(a) * rad;
    }
    for (int i = 0; i < 10; i++) {
      int j = (i + 1) % 10;
      g->fillTriangle(x0 + P(32), y0 + P(33), px[i], py[i], px[j], py[j], c);
    }
  } else if (!strcmp(id, "sun")) {
    uint16_t c = hex565(0xFFB703);
    for (int i = 0; i < 8; i++) {
      float a = i * PI / 4;
      thickLine(g, x0 + P(32) + cosf(a) * P(20), y0 + P(32) + sinf(a) * P(20), x0 + P(32) + cosf(a) * P(28),
                y0 + P(32) + sinf(a) * P(28), max(2, (int)P(4)), c);
    }
    g->fillCircle(x0 + P(32), y0 + P(32), P(14), c);
  } else if (!strcmp(id, "moon")) {
    g->fillCircle(x0 + P(32), y0 + P(32), P(22), hex565(0xCDD6FF));
    g->fillCircle(x0 + P(44), y0 + P(24), P(19), bg);
  } else {
    g->fillCircle(cx, cy, size / 3, hex565(0xCCCCCC));
  }
#undef P
}

// "A drawing", "Good night"... a short description for lists and cards
String describe(const char *kind, const char *body) {
  if (!strcmp(kind, "drawing")) return "A drawing";
  if (!strcmp(kind, "voice")) return "A voice note";
  if (!strcmp(kind, "reaction")) {
    for (int i = 0; i < 6; i++) if (!strcmp(body, REACTIONS[i])) return REACTION_LABELS[i];
    return "A reaction";
  }
  return cleanText(body);
}
