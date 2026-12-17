// Drawing helpers: the display, fonts, colours, wallpaper, text and icons.
#pragma once
#include <Arduino_GFX_Library.h>
#include <U8g2lib.h>   // only for its fonts (they include Romanian letters: ă â î ș ț)
#include "config.h"

Arduino_DataBus *bus = new Arduino_ESP32SPI(TFT_DC, TFT_CS, TFT_SCK, TFT_MOSI, TFT_MISO, VSPI);
Arduino_GFX *gfx = new Arduino_ILI9341(bus, TFT_RST, ROTATION);

// The clock is drawn off-screen first and copied in one go, so it never flickers
#define CLOCK_X 50
#define CLOCK_Y 26
#define CLOCK_W 220
#define CLOCK_H 66
Arduino_Canvas *clockCanvas = nullptr;

// ---- Fonts ----
#define F_CLOCK u8g2_font_logisoso50_tn
#define F_TITLE u8g2_font_helvB14_te
#define F_TEXT  u8g2_font_helvR14_te
#define F_BOLD  u8g2_font_helvB12_te
#define F_SMALL u8g2_font_helvR10_te
#define F_TINY  u8g2_font_helvR08_te

// ---- Theme: colours taken from the wallpaper chosen in the app ----
struct Theme {
  uint32_t top, bottom, inkHex, accentHex, cardHex, bgHex;
  uint16_t ink, mute, accent, card, bg, onAccent;
  bool light;
  bool dim;
};
Theme theme;

static uint32_t dimHex(uint32_t c) { return theme.dim ? mixHex(c, 0x000000, 150) : c; }

void applyTheme(int wallpaper, bool dim) {
  const Wallpaper &w = WALLPAPERS[constrain(wallpaper, 0, WALLPAPER_COUNT - 1)];
  theme.dim = dim;
  theme.light = w.light && !dim;
  theme.top = dimHex(w.top);
  theme.bottom = dimHex(w.bottom);
  theme.inkHex = dim ? mixHex(w.light ? w.top : w.ink, 0x000000, 60) : w.ink;
  theme.accentHex = dimHex(w.accent);
  theme.bgHex = theme.top;
  theme.cardHex = mixHex(theme.top, theme.inkHex, theme.light ? 22 : 30);
  theme.ink = hex565(theme.inkHex);
  theme.mute = hex565(mixHex(theme.inkHex, theme.top, 100));
  theme.accent = hex565(theme.accentHex);
  theme.card = hex565(theme.cardHex);
  theme.bg = hex565(theme.bgHex);
  theme.onAccent = hex565(theme.light ? 0xFFFFFF : theme.top);
}

// ---- Wallpaper: a soft vertical gradient with three large, faint circles ----
struct Bubble { int x, y, r; };
static const Bubble BUBBLES[3] = {{262, 46, 74}, {34, 196, 92}, {300, 214, 44}};

// Paints the screen area (x, y, w, h) of the wallpaper onto g, shifted by (ox, oy)
void paintWallpaper(Arduino_GFX *g, int x, int y, int w, int h, int ox = 0, int oy = 0) {
  uint32_t tint = theme.light ? 0xFFFFFF : theme.inkHex;
  g->startWrite();
  for (int yy = y; yy < y + h; yy++) {
    uint32_t base = mixHex(theme.top, theme.bottom, yy * 255 / (SCREEN_H - 1));
    g->writeFastHLine(x - ox, yy - oy, w, hex565(base));
    uint16_t soft = hex565(mixHex(base, tint, theme.light ? 70 : 20));
    for (const Bubble &b : BUBBLES) {
      int dy = yy - b.y;
      if (dy <= -b.r || dy >= b.r) continue;
      int half = (int)sqrtf((float)(b.r * b.r - dy * dy));
      int x0 = max(x, b.x - half), x1 = min(x + w, b.x + half);
      if (x1 > x0) g->writeFastHLine(x0 - ox, yy - oy, x1 - x0, soft);
    }
  }
  g->endWrite();
}

// ---- Text ----
// Keeps the letters the fonts have (Latin, with Romanian diacritics) and replaces the rest
String cleanText(const char *s) {
  String o;
  const uint8_t *p = (const uint8_t *)s;
  while (*p) {
    uint8_t c = *p;
    if (c < 0x80) {
      if (c == '\t') o += ' ';
      else if (c >= 32 || c == '\n') o += (char)c;
      p++;
      continue;
    }
    uint32_t cp = 0;
    int n = 1;
    if ((c & 0xE0) == 0xC0 && p[1]) { cp = ((c & 0x1F) << 6) | (p[1] & 0x3F); n = 2; }
    else if ((c & 0xF0) == 0xE0 && p[1] && p[2]) { cp = ((c & 0x0F) << 12) | ((p[1] & 0x3F) << 6) | (p[2] & 0x3F); n = 3; }
    else if ((c & 0xF8) == 0xF0 && p[1] && p[2] && p[3]) { cp = 0x1F600; n = 4; }
    if (cp >= 0xA0 && cp <= 0x2FF) {
      for (int i = 0; i < n; i++) o += (char)p[i];   // the font has it
    } else {
      switch (cp) {
        case 0x201E: case 0x201C: case 0x201D: o += '"'; break;
        case 0x2018: case 0x2019: o += '\''; break;
        case 0x2013: case 0x2014: o += '-'; break;
        case 0x2026: o += "..."; break;
        case 0x2764: o += "<3"; break;
        default: break;   // emoji and other symbols the font does not have
      }
    }
    p += n;
  }
  return o;
}

void useFont(Arduino_GFX *g, const uint8_t *f) {
  g->setFont(f);
  g->setUTF8Print(true);
  g->setTextWrap(false);
  g->setTextSize(1);
}

int textWidth(Arduino_GFX *g, const String &s) {
  int16_t x1, y1;
  uint16_t w, h;
  g->getTextBounds(s, 0, 100, &x1, &y1, &w, &h);
  return w + max(0, (int)x1);
}

void textAt(Arduino_GFX *g, int x, int baseline, const String &s, uint16_t color) {
  g->setTextColor(color);
  g->setCursor(x, baseline);
  g->print(s);
}

void textCenter(Arduino_GFX *g, int cx, int baseline, const String &s, uint16_t color) {
  textAt(g, cx - textWidth(g, s) / 2, baseline, s, color);
}

static bool isContinuation(char c) { return ((uint8_t)c & 0xC0) == 0x80; }

// Shortens text to fit maxW pixels, adding "..."
String fitText(Arduino_GFX *g, String s, int maxW) {
  s.replace("\n", " ");
  if (textWidth(g, s) <= maxW) return s;
  while (s.length() > 0) {
    int cut = s.length() - 1;
    while (cut > 0 && isContinuation(s[cut])) cut--;
    s.remove(cut);
    s.trim();
    if (textWidth(g, s + "...") <= maxW) return s + "...";
  }
  return "...";
}

// Splits text into lines no wider than maxW (does not cut words unless one is too long)
int wrapText(Arduino_GFX *g, const String &text, int maxW, String *lines, int maxLines) {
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
      if (textWidth(g, candidate) <= maxW) {
        line = candidate;
      } else if (line.length()) {
        lines[n++] = line;
        line = word;
      } else {
        // a single word longer than the line: cut it
        String part;
        for (int k = 0; k < (int)word.length(); k++) {
          String next = part + word[k];
          if (!isContinuation(word[k]) && textWidth(g, next) > maxW && part.length()) {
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

// ---- Icons (same shapes as web/src/components/ReactionIcon.tsx) ----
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
    for (int i = 0; i <= 12; i++) {   // the smile: a short arc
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

// Small line icons, about 20 px
void iconList(Arduino_GFX *g, int cx, int cy, uint16_t c) {
  for (int i = -1; i <= 1; i++) g->fillRoundRect(cx - 8, cy + i * 6 - 1, 16, 3, 1, c);
}
void iconPen(Arduino_GFX *g, int cx, int cy, uint16_t c) {
  thickLine(g, cx - 6, cy + 6, cx + 5, cy - 5, 4, c);
  g->fillTriangle(cx - 9, cy + 9, cx - 8, cy + 4, cx - 4, cy + 8, c);
}
void iconHeart(Arduino_GFX *g, int cx, int cy, uint16_t c) { heartShape(g, cx, cy - 1, 4.5f, c); }
void iconPlay(Arduino_GFX *g, int cx, int cy, int r, uint16_t c) {
  g->fillTriangle(cx - r * 0.45f, cy - r * 0.6f, cx - r * 0.45f, cy + r * 0.6f, cx + r * 0.65f, cy, c);
}
void iconPause(Arduino_GFX *g, int cx, int cy, int r, uint16_t c) {
  g->fillRoundRect(cx - r * 0.45f, cy - r * 0.55f, r * 0.32f, r * 1.1f, 2, c);
  g->fillRoundRect(cx + r * 0.13f, cy - r * 0.55f, r * 0.32f, r * 1.1f, 2, c);
}
void iconBack(Arduino_GFX *g, int cx, int cy, uint16_t c) {
  thickLine(g, cx + 3, cy - 7, cx - 4, cy, 3, c);
  thickLine(g, cx - 4, cy, cx + 3, cy + 7, 3, c);
}
void iconWave(Arduino_GFX *g, int cx, int cy, uint16_t c) {
  const int h[5] = {4, 9, 13, 8, 5};
  for (int i = 0; i < 5; i++) g->fillRoundRect(cx - 9 + i * 4, cy - h[i] / 2, 2, h[i], 1, c);
}
void iconScribble(Arduino_GFX *g, int cx, int cy, uint16_t c) {
  int px = cx - 8, py = cy + 3;
  for (int i = 1; i <= 8; i++) {
    int x = cx - 8 + i * 2, y = cy + (int)(sinf(i * 0.9f) * 5);
    thickLine(g, px, py, x, y, 2, c);
    px = x;
    py = y;
  }
}
void iconText(Arduino_GFX *g, int cx, int cy, uint16_t c) {
  g->fillRoundRect(cx - 8, cy - 6, 16, 2, 1, c);
  g->fillRoundRect(cx - 8, cy - 1, 16, 2, 1, c);
  g->fillRoundRect(cx - 8, cy + 4, 10, 2, 1, c);
}

void kindIcon(Arduino_GFX *g, const char *kind, const char *body, int cx, int cy, uint16_t c, uint16_t bg) {
  if (!strcmp(kind, "drawing")) iconScribble(g, cx, cy, c);
  else if (!strcmp(kind, "voice")) iconWave(g, cx, cy, c);
  else if (!strcmp(kind, "reaction")) drawReaction(g, body, cx, cy, 22, bg);
  else iconText(g, cx, cy, c);
}

// "a drawing", "Good night"... a short description for lists and cards
String describe(const char *kind, const char *body) {
  if (!strcmp(kind, "drawing")) return "A drawing";
  if (!strcmp(kind, "voice")) return "A voice note";
  if (!strcmp(kind, "reaction")) {
    for (int i = 0; i < 6; i++) if (!strcmp(body, REACTIONS[i])) return REACTION_LABELS[i];
    return "A reaction";
  }
  return cleanText(body);
}
