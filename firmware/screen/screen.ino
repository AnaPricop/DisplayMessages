// =====================================================================
//  Display Messages - the screen
//
//  Home:     clock, date, the newest message, and three buttons (Messages, Draw, Send)
//  Messages: everything sent both ways; tap one to read it, watch it or hear it
//  Draw:     draw with the stylus and send it to the phone
//  Send:     a reaction or a quick phrase, with one tap
//
//  Controls:
//    encoder turn  = volume (in Draw: pen colour)    encoder press = replay / play (in Draw: pen size)
//    green button  = the main action                 black button  = back (in Draw: undo, hold = leave)
//    stylus        = tap buttons, drag lists up and down, draw
//
//  Libraries (Library Manager): "GFX Library for Arduino", "XPT2046_Touchscreen", "ArduinoJson" (v7).
//  Board: ESP32 Dev Module. Secrets live in secrets.h (copy secrets.example.h). Never commit it.
// =====================================================================

#include <ArduinoOTA.h>
#include <Preferences.h>
#include <time.h>
#include "config.h"
#include "types.h"
#include "ui.h"
#include "input.h"
#include "net.h"

// ---------------------------------------------------------------------
// State
// ---------------------------------------------------------------------
enum Page { PAGE_HOME, PAGE_LIST, PAGE_VIEW, PAGE_DRAW, PAGE_SEND };
Page page = PAGE_HOME;
Page viewReturn = PAGE_HOME;

Settings settings;
bool quietNow = false;
Preferences prefs;
int volume = 40;                 // kept on the screen itself, changed with the encoder
unsigned long volumeShownUntil = 0;

UnreadItem unread[MAX_UNREAD];
int unreadCount = 0;             // known locally, oldest first
int serverUnread = 0;            // what the database says

HistoryItem history[MAX_HISTORY];
int historyCount = 0;
bool historyLoading = false, historyEnd = false;
int listTop = 0;

FullMessage *viewMsg = nullptr;
long viewId = 0;
bool viewLoading = false;
int viewScroll = 0;
String viewLines[40];
int viewLineCount = 0;
unsigned long lastVoiceDraw = 0;

int dragStartY = -1;             // finger-scrolling in lists and long messages

Stroke editStrokes[EDIT_MAX_STROKES];
int16_t editPoints[EDIT_MAX_POINTS * 2];
DrawingBuf editDrawing{editStrokes, editPoints, EDIT_MAX_STROKES, EDIT_MAX_POINTS};
int penColor = 0, penWidth = 1;
bool stroking = false;

bool awaitingSend = false;
unsigned long toastUntil = 0;

int lastMinute = -1, lastDay = -1;
bool lastOnline = false;
int shownCode = 0;
unsigned long lastLed = 0;
bool ledOn = false;

const char *DAYS[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
const char *MONTHS[] = {"January", "February", "March", "April", "May", "June", "July",
                        "August", "September", "October", "November", "December"};

// ---------------------------------------------------------------------
// Sound
// ---------------------------------------------------------------------
const int RATE = 16000;

void startSound() {
  i2s_config_t cfg;
  memset(&cfg, 0, sizeof(cfg));
  cfg.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX);
  cfg.sample_rate = RATE;
  cfg.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
  cfg.channel_format = I2S_CHANNEL_FMT_ONLY_LEFT;
  cfg.communication_format = I2S_COMM_FORMAT_STAND_I2S;
  cfg.dma_buf_count = 8;
  cfg.dma_buf_len = 256;
  cfg.tx_desc_auto_clear = true;
  i2s_pin_config_t pins;
  memset(&pins, 0, sizeof(pins));
  pins.mck_io_num = I2S_PIN_NO_CHANGE;
  pins.bck_io_num = I2S_BCLK;
  pins.ws_io_num = I2S_LRC;
  pins.data_out_num = I2S_DIN;
  pins.data_in_num = I2S_PIN_NO_CHANGE;
  i2s_driver_install(I2S_NUM_0, &cfg, 0, NULL);
  i2s_set_pin(I2S_NUM_0, &pins);
  i2s_zero_dma_buffer(I2S_NUM_0);
}

void tone16(float freq, int ms) {
  static int16_t buf[256];
  int total = RATE * ms / 1000;
  float amp = 30000.0f * volume / 100.0f;
  float phase = 0, step = 2.0f * PI * freq / RATE;
  int done = 0;
  while (done < total) {
    int n = min(256, total - done);
    for (int i = 0; i < n; i++) {
      int pos = done + i;
      float env = 1.0f;
      if (pos < 120) env = pos / 120.0f;
      if (total - pos < 400) env = (total - pos) / 400.0f;   // fades out like a small bell
      buf[i] = (int16_t)(sinf(phase) * amp * env);
      phase += step;
      if (phase > 2.0f * PI) phase -= 2.0f * PI;
    }
    size_t written;
    i2s_write(I2S_NUM_0, buf, n * sizeof(int16_t), &written, portMAX_DELAY);
    done += n;
  }
}

bool canChime() { return !quietNow && !voicePlaying && volume > 0; }
void chimeNew()  { if (canChime()) { tone16(784, 110); tone16(1175, 220); } }
void chimeSent() { if (canChime()) { tone16(1047, 70); tone16(1568, 140); } }
void chimeBack() { if (canChime()) tone16(523, 45); }
void chimeTick() { if (!voicePlaying && volume > 0) tone16(1319, 25); }

// ---------------------------------------------------------------------
// Time helpers
// ---------------------------------------------------------------------
bool localNow(struct tm &t) { return getLocalTime(&t, 0); }

bool inQuietHours() {
  if (!settings.quiet) return false;
  struct tm t;
  if (!localNow(t)) return false;
  int h = t.tm_hour, a = settings.quietFrom, b = settings.quietTo;
  if (a == b) return false;
  return a < b ? (h >= a && h < b) : (h >= a || h < b);
}

// "20:01" today, "Yesterday 20:01", "Mon 20:01" or "3 Dec"
String whenText(time_t at) {
  if (!at) return "";
  struct tm l, now;
  localtime_r(&at, &l);
  char hm[6];
  snprintf(hm, sizeof(hm), "%02d:%02d", l.tm_hour, l.tm_min);
  if (!localNow(now)) return hm;
  long dayNow = now.tm_year * 400L + now.tm_yday, dayAt = l.tm_year * 400L + l.tm_yday;
  if (dayNow == dayAt) return hm;
  if (dayNow - dayAt == 1) return String("Yesterday ") + hm;
  if (dayNow - dayAt < 7) return String(DAYS[l.tm_wday]).substring(0, 3) + " " + hm;
  return String(l.tm_mday) + " " + String(MONTHS[l.tm_mon]).substring(0, 3);
}

void refreshTheme() {
  quietNow = inQuietHours();
  applyTheme(settings.theme, quietNow);
}

// ---------------------------------------------------------------------
// Overlays: a toast at the top, the volume bar on the left
// ---------------------------------------------------------------------
void redrawPage(bool animate);

void showToast(const String &msg) {
  int w = min(296, textWidth(F_BOLD, msg) + 36);
  int x = (SCREEN_W - w) / 2;
  pill(gfx, x, 8, w, 30, theme.ink);
  textCenter(gfx, F_BOLD, SCREEN_W / 2, 28, msg, theme.bg, theme.ink);
  toastUntil = millis() + 1800;
}

void drawVolume() {
  const int x = 10, y = 44, w = 18, h = 140;
  gfx->fillRoundRect(x - 4, y - 4, w + 8, h + 34, 12, theme.bg);
  gfx->fillRoundRect(x, y, w, h, 9, theme.card);
  int filled = h * volume / 100;
  if (filled > 0) gfx->fillRoundRect(x, y + h - filled, w, filled, min(9, filled / 2), theme.ink);
  textCenter(gfx, F_TINY, x + w / 2, y + h + 20, String(volume), theme.mute, theme.bg);
}

void changeVolume(int steps) {
  int v = constrain(volume + steps * 5, 0, 100);
  if (v == volume) return;
  volume = v;
  voiceVolume = v;
  drawVolume();
  volumeShownUntil = millis() + 1500;
  chimeTick();
}

// ---------------------------------------------------------------------
// Shared pieces
// ---------------------------------------------------------------------
// Title on the left, a small "Back" button on the right
void drawTitleBar(const String &title) {
  gfx->fillRect(0, 0, SCREEN_W, 44, theme.bg);
  textAt(gfx, F_TITLE, 16, 30, fitText(F_TITLE, title, 210), theme.ink, theme.bg);
  button(gfx, 246, 10, 62, 26, "Back", false);
  gfx->drawFastHLine(0, 44, SCREEN_W, theme.line);
}
bool tappedBack(const TouchEvent &t) { return t.y < 44 && t.x > 230; }

void drawStatus() {
  gfx->fillRect(0, 0, SCREEN_W, 36, theme.bg);
  textAt(gfx, F_SMALL, 16, 26, fitText(F_SMALL, cleanText(settings.name), 150), theme.mute, theme.bg);
  int x = SCREEN_W - 16;
  gfx->fillCircle(x, 21, 4, online ? hex565(LED_ON_COLOR) : hex565(0xE5484D));
  String note;
  if (!online) {
    note = WiFi.status() != WL_CONNECTED ? String("no Wi-Fi")
                                         : String("error ") + lastSyncCode + "  " + WiFi.RSSI() + " dBm";
  } else if (quietNow) {
    note = "quiet hours";
  }
  if (note.length()) textRight(gfx, F_TINY, x - 10, 25, note, theme.mute, theme.bg);
  lastOnline = online;
  shownCode = lastSyncCode;
}

// ---------------------------------------------------------------------
// HOME
// ---------------------------------------------------------------------
void drawClock() {
  struct tm t;
  char hm[6] = "--:--";
  if (localNow(t)) snprintf(hm, sizeof(hm), "%02d:%02d", t.tm_hour, t.tm_min);
  clockCanvas->fillScreen(theme.bg);
  int w = textWidth(F_CLOCK, hm);
  blendText(clockCanvas->getFramebuffer(), CLOCK_W, CLOCK_H, F_CLOCK, (CLOCK_W - w) / 2, 54, hm, theme.ink);
  clockCanvas->flush();
}

void drawDate() {
  gfx->fillRect(0, 106, SCREEN_W, 30, theme.bg);
  struct tm t;
  if (!localNow(t)) return;
  String d = String(DAYS[t.tm_wday]) + ", " + t.tm_mday + " " + MONTHS[t.tm_mon];
  textCenter(gfx, F_TEXT, SCREEN_W / 2, 128, d, theme.mute, theme.bg);
}

void drawCard() {
  gfx->fillRect(0, 142, SCREEN_W, 52, theme.bg);
  gfx->fillRoundRect(16, 146, 288, 44, 14, theme.card);
  if (unreadCount == 0) {
    textCenter(gfx, F_SMALL, SCREEN_W / 2, 173, serverUnread > 0 ? "New messages" : "No new messages", theme.mute,
               theme.card);
    return;
  }
  UnreadItem &u = unread[unreadCount - 1];
  String title = describe(u.kind, u.body);
  if (!strcmp(u.kind, "drawing")) title = "New drawing";
  if (!strcmp(u.kind, "voice")) title = "New voice note";
  String right = whenText(u.at);
  if (unreadCount > 1) right = String("+") + (unreadCount - 1) + "   " + right;
  gfx->fillCircle(34, 168, 5, theme.accent);
  int rw = textWidth(F_SMALL, right);
  textRight(gfx, F_SMALL, 292, 173, right, theme.mute, theme.card);
  textAt(gfx, F_BOLD, 48, 173, fitText(F_BOLD, title, 236 - rw), theme.ink, theme.card);
}

const int DOCK_X[3] = {16, 115, 214};
const int DOCK_W = 90;
const char *DOCK_LABELS[3] = {"Messages", "Draw", "Send"};

void drawDock() {
  gfx->fillRect(0, 196, SCREEN_W, SCREEN_H - 196, theme.bg);
  for (int i = 0; i < 3; i++) button(gfx, DOCK_X[i], 200, DOCK_W, 32, DOCK_LABELS[i], i == 0 && serverUnread > 0);
}

void drawHome() {
  gfx->fillScreen(theme.bg);
  drawStatus();
  drawClock();
  drawDate();
  drawCard();
  drawDock();
}

void goHome() {
  page = PAGE_HOME;
  drawHome();
}

// ---------------------------------------------------------------------
// LIST
// ---------------------------------------------------------------------
const int ROW_H = 46, ROW_Y = 46, ROWS = 4;

void drawRow(int idx, int slot) {
  int y = ROW_Y + slot * ROW_H;
  gfx->fillRect(0, y, SCREEN_W, ROW_H, theme.bg);
  if (idx >= historyCount) return;
  HistoryItem &h = history[idx];
  if (!h.out && !h.read) gfx->fillCircle(18, y + 16, 4, theme.accent);
  textAt(gfx, F_TEXT, 30, y + 22, fitText(F_TEXT, describe(h.kind, h.body), 276), theme.ink, theme.bg);
  String sub = String(h.out ? "Sent from here" : "From your phone") + "  " + whenText(h.at);
  textAt(gfx, F_SMALL, 30, y + 39, sub, theme.mute, theme.bg);
  gfx->drawFastHLine(30, y + ROW_H - 1, SCREEN_W - 46, theme.line);
}

void drawRows() {
  for (int s = 0; s < ROWS; s++) drawRow(listTop + s, s);
}

void drawList() {
  gfx->fillScreen(theme.bg);
  drawTitleBar("Messages");
  if (!historyCount) {
    textCenter(gfx, F_TEXT, SCREEN_W / 2, 140, historyLoading ? "Loading..." : "Nothing here yet", theme.mute, theme.bg);
    return;
  }
  drawRows();
}

void enterList() {
  page = PAGE_LIST;
  historyCount = 0;
  listTop = 0;
  historyEnd = false;
  historyLoading = true;
  drawList();
  sendCommand(CMD_HISTORY, 0);
}

void scrollList(int rows) {
  int top = constrain(listTop + rows, 0, max(0, historyCount - ROWS));
  if (top != listTop) {
    listTop = top;
    drawRows();
  }
  // near the end: fetch older messages
  if (listTop + ROWS >= historyCount - 1 && !historyEnd && !historyLoading && historyCount < MAX_HISTORY && historyCount) {
    historyLoading = true;
    sendCommand(CMD_HISTORY, history[historyCount - 1].id);
  }
}

// ---------------------------------------------------------------------
// VIEW: one message
// ---------------------------------------------------------------------
void removeUnread(long id) {
  for (int i = 0; i < unreadCount; i++) {
    if (unread[i].id != id) continue;
    for (int k = i + 1; k < unreadCount; k++) unread[k - 1] = unread[k];
    unreadCount--;
    if (serverUnread > 0) serverUnread--;
    return;
  }
}

void drawOpening() {
  gfx->fillScreen(theme.bg);
  textCenter(gfx, F_TEXT, SCREEN_W / 2, 126, "Opening...", theme.mute, theme.bg);
}

void openMessage(long id, bool incoming, bool isRead) {
  if (page != PAGE_VIEW) viewReturn = page;
  page = PAGE_VIEW;
  viewId = id;
  viewLoading = true;
  viewScroll = 0;
  if (viewMsg) { delete viewMsg; viewMsg = nullptr; }
  drawOpening();
  sendCommand(CMD_OPEN, id);
  if (incoming && !isRead) {
    sendCommand(CMD_READ, id);
    removeUnread(id);
    for (int i = 0; i < historyCount; i++) if (history[i].id == id) history[i].read = true;
  }
}

void openNewest() {
  if (unreadCount) openMessage(unread[unreadCount - 1].id, true, false);
  else enterList();
}

bool isKind(const char *k) { return viewMsg && !strcmp(viewMsg->kind, k); }

// Draws a drawing; with animate it replays stroke by stroke. Returns false if interrupted.
bool paintDrawing(DrawingBuf &d, int ox, int oy, float scale, bool animate) {
  int perPoint = 0;
  if (animate && d.nPoints) perPoint = constrain(2600 / d.nPoints, 1, 14);   // about 3 seconds in total
  for (int s = 0; s < d.nStrokes; s++) {
    Stroke &st = d.strokes[s];
    uint16_t c = hex565(st.color);
    int w = max(1, (int)(st.width * scale + 0.5f));
    int16_t *p = d.pts + st.start * 2;
    int px = ox + p[0] * scale, py = oy + p[1] * scale;
    if (st.count == 1) {
      gfx->fillCircle(px, py, max(1, w / 2), c);
      continue;
    }
    for (int i = 1; i < st.count; i++) {
      int x = ox + p[i * 2] * scale, y = oy + p[i * 2 + 1] * scale;
      thickLine(gfx, px, py, x, y, w, c);
      px = x;
      py = y;
      if (perPoint) {
        delay(perPoint);
        if (digitalRead(BTN_BLACK) == LOW) return false;
      }
    }
    if (animate) delay(60);
  }
  return true;
}

// Bottom row: "Back" on the left and, if given, the main action on the right
void drawFooter(const char *action) {
  gfx->fillRect(0, 194, SCREEN_W, 46, theme.bg);
  button(gfx, 16, 200, 96, 32, "Back", false);
  if (action) button(gfx, 168, 200, 136, 32, action, true);
}
bool tappedFooterBack(const TouchEvent &t) { return t.y >= 194 && t.x < 130; }
bool tappedFooterAction(const TouchEvent &t) { return t.y >= 194 && t.x > 160; }

const int TEXT_LINES = 6, LINE_H = 24;

void drawViewText() {
  gfx->fillRect(0, 46, SCREEN_W, 146, theme.bg);
  for (int k = 0; k < TEXT_LINES && viewScroll + k < viewLineCount; k++) {
    textAt(gfx, F_TEXT, 16, 70 + k * LINE_H, viewLines[viewScroll + k], theme.ink, theme.bg);
  }
  if (viewLineCount > TEXT_LINES) {   // a thin scroll bar on the right
    int track = 140, h = max(16, track * TEXT_LINES / viewLineCount);
    int y = 50 + (track - h) * viewScroll / max(1, viewLineCount - TEXT_LINES);
    gfx->fillRoundRect(310, 50, 4, track, 2, theme.card);
    gfx->fillRoundRect(310, y, 4, h, 2, theme.mute);
  }
}

void playIcon(int cx, int cy, bool playing, uint16_t c) {
  if (playing) {
    gfx->fillRoundRect(cx - 11, cy - 14, 8, 28, 3, c);
    gfx->fillRoundRect(cx + 3, cy - 14, 8, 28, 3, c);
  } else {
    gfx->fillTriangle(cx - 9, cy - 16, cx - 9, cy + 16, cx + 16, cy, c);
  }
}

void drawVoiceFace() {
  gfx->fillRect(0, 46, SCREEN_W, 146, theme.bg);
  gfx->fillCircle(160, 108, 38, theme.accent);
  playIcon(160, 108, voicePlaying, theme.onAccent);
  int total = max(1, viewMsg ? viewMsg->ms : 1);
  long pos = voicePlaying ? min((long)total, (long)voicePosMs) : 0;
  pill(gfx, 60, 160, 200, 6, theme.card);
  if (pos > 0) pill(gfx, 60, 160, max(6, (int)(200L * pos / total)), 6, theme.accent);
  char buf[24];
  long shown = voicePlaying ? pos : total;
  snprintf(buf, sizeof(buf), "%ld:%02ld", shown / 60000, (shown / 1000) % 60);
  textCenter(gfx, F_SMALL, 160, 186, buf, theme.mute, theme.bg);
}

void drawViewHeader() {
  gfx->fillRect(0, 0, SCREEN_W, 46, theme.bg);
  String title = viewMsg->out ? "Sent from here" : "From your phone";
  textAt(gfx, F_TITLE, 16, 30, title, theme.ink, theme.bg);
  textRight(gfx, F_SMALL, 304, 29, whenText(viewMsg->at), theme.mute, theme.bg);
  gfx->drawFastHLine(0, 44, SCREEN_W, theme.line);
}

void renderView(bool animate) {
  if (!viewMsg || !viewMsg->ok) {
    gfx->fillScreen(theme.bg);
    textCenter(gfx, F_TEXT, SCREEN_W / 2, 120, "Could not open this message", theme.mute, theme.bg);
    drawFooter(nullptr);
    return;
  }
  bool incoming = !viewMsg->out;
  if (isKind("drawing")) {
    gfx->fillScreen(hex565(DRAW_BG));
    paintDrawing(viewDrawing, 0, 0, 1.0f, animate);
    pill(gfx, 8, 8, 58, 26, hex565(0x2A2A33));   // a visible way out (the black button works too)
    textCenter(gfx, F_BOLD, 37, 26, "Back", hex565(0xFFFFFF), hex565(0x2A2A33));
    return;
  }
  gfx->fillScreen(theme.bg);
  drawViewHeader();
  if (isKind("voice")) {
    drawVoiceFace();
    drawFooter(voicePlaying ? "Stop" : "Play");
  } else if (isKind("reaction")) {
    drawReaction(gfx, viewMsg->body.c_str(), 160, 106, 100, theme.bg);
    textCenter(gfx, F_TITLE, 160, 182, describe("reaction", viewMsg->body.c_str()), theme.ink, theme.bg);
    drawFooter(incoming ? "Send a heart" : nullptr);
  } else {
    viewLineCount = wrapText(F_TEXT, cleanText(viewMsg->body.c_str()), 284, viewLines, 40);
    drawViewText();
    drawFooter(incoming ? "Send a heart" : nullptr);
  }
}

void toggleVoice() {
  if (!viewMsg || !isKind("voice")) return;
  if (voicePlaying) {
    voiceStop = true;
  } else if (viewMsg->audio.length()) {
    voiceVolume = volume;
    sendCommand(CMD_PLAY, 0, nullptr, nullptr, new String(viewMsg->audio));
    voicePlaying = true;   // shown at once; the network task confirms
  }
  drawVoiceFace();
  drawFooter(voicePlaying ? "Stop" : "Play");
}

void leaveView() {
  if (voicePlaying) voiceStop = true;
  chimeBack();
  if (viewMsg) { delete viewMsg; viewMsg = nullptr; }
  if (viewReturn == PAGE_LIST) {
    page = PAGE_LIST;
    drawList();
  } else {
    goHome();
  }
}

void sendHeart() {
  if (awaitingSend) return;
  awaitingSend = true;
  sendCommand(CMD_SEND, 0, "reaction", "heart");
}

// ---------------------------------------------------------------------
// DRAW
// ---------------------------------------------------------------------
#define AREA_X 16
#define AREA_Y 24
#define AREA_W 288
#define AREA_H 216
const float AREA_SCALE = 0.9f;   // 320x240 drawing space shown as 288x216

// Toolbar: Back | 8 colours (tap one) | pen size | Undo | Send
#define SWATCH_X0 56
#define SWATCH_STEP 17
#define SIZE_X 196
const uint16_t TOOL_BG = 0x0841;   // almost black

void drawToolbar() {
  gfx->fillRect(0, 0, SCREEN_W, AREA_Y, TOOL_BG);
  uint16_t ink = hex565(0xE8E8EE), chip = hex565(0x2A2A33);
  pill(gfx, 3, 3, 42, 18, chip);
  textCenter(gfx, F_TINY, 24, 16, "Back", ink, chip);
  for (int i = 0; i < 8; i++) {
    int cx = SWATCH_X0 + i * SWATCH_STEP;
    if (i == penColor) gfx->drawCircle(cx, 12, 9, ink);
    gfx->fillCircle(cx, 12, i == penColor ? 7 : 5, hex565(PEN_COLORS[i]));
  }
  gfx->fillRoundRect(SIZE_X - 11, 2, 22, 20, 6, chip);
  int r = max(1, (int)(PEN_WIDTHS[penWidth] * AREA_SCALE / 2));
  gfx->fillCircle(SIZE_X, 12, r, hex565(PEN_COLORS[penColor]));
  pill(gfx, 214, 3, 44, 18, chip);
  textCenter(gfx, F_TINY, 236, 16, "Undo", ink, chip);
  uint16_t green = hex565(LED_ON_COLOR);
  pill(gfx, 262, 3, 54, 18, green);
  textCenter(gfx, F_TINY, 289, 16, "Send", TOOL_BG, green);
}

void drawEditor() {
  gfx->fillScreen(TOOL_BG);
  gfx->fillRect(AREA_X, AREA_Y, AREA_W, AREA_H, hex565(DRAW_BG));
  drawToolbar();
  paintDrawing(editDrawing, AREA_X, AREA_Y, AREA_SCALE, false);
}

void enterDraw() {
  page = PAGE_DRAW;
  editDrawing.clear();
  stroking = false;
  drawEditor();
}

bool inArea(int x, int y) { return x >= AREA_X && x < AREA_X + AREA_W && y >= AREA_Y && y < AREA_Y + AREA_H; }
int16_t toDrawX(int x) { return constrain((int)((x - AREA_X) / AREA_SCALE + 0.5f), 0, 319); }
int16_t toDrawY(int y) { return constrain((int)((y - AREA_Y) / AREA_SCALE + 0.5f), 0, 239); }
int toAreaX(int16_t px) { return AREA_X + px * AREA_SCALE; }
int toAreaY(int16_t py) { return AREA_Y + py * AREA_SCALE; }

void drawFull() { showToast("The drawing is full"); }

void penDown(int x, int y) {
  if (!editDrawing.beginStroke(PEN_COLORS[penColor], PEN_WIDTHS[penWidth])) { drawFull(); return; }
  if (!editDrawing.addPoint(toDrawX(x), toDrawY(y))) { editDrawing.dropEmptyLast(); drawFull(); return; }
  stroking = true;
  int w = max(1, (int)(PEN_WIDTHS[penWidth] * AREA_SCALE + 0.5f));
  gfx->fillCircle(x, y, max(1, w / 2), hex565(PEN_COLORS[penColor]));
}

void penMove(int x, int y) {
  if (!stroking) return;
  int16_t dx = toDrawX(x), dy = toDrawY(y);
  Stroke &st = editDrawing.strokes[editDrawing.nStrokes - 1];
  int16_t *last = editDrawing.pts + (st.start + st.count - 1) * 2;
  if (abs(dx - last[0]) < 2 && abs(dy - last[1]) < 2) return;
  int lx = toAreaX(last[0]), ly = toAreaY(last[1]);
  if (!editDrawing.addPoint(dx, dy)) { stroking = false; drawFull(); return; }
  int w = max(1, (int)(PEN_WIDTHS[penWidth] * AREA_SCALE + 0.5f));
  thickLine(gfx, lx, ly, toAreaX(dx), toAreaY(dy), w, hex565(PEN_COLORS[penColor]));
}

void undoStroke() {
  if (!editDrawing.nStrokes) return;
  editDrawing.undo();
  gfx->fillRect(AREA_X, AREA_Y, AREA_W, AREA_H, hex565(DRAW_BG));
  paintDrawing(editDrawing, AREA_X, AREA_Y, AREA_SCALE, false);
}

// Same JSON shape as the app: {"s":[{"c":"#rrggbb","w":4,"p":[x,y,...]}]}
String *drawingJson() {
  String *j = new String();
  j->reserve(editDrawing.nPoints * 8 + editDrawing.nStrokes * 32 + 16);
  *j += "{\"s\":[";
  char tmp[40];
  for (int s = 0; s < editDrawing.nStrokes; s++) {
    Stroke &st = editDrawing.strokes[s];
    snprintf(tmp, sizeof(tmp), "%s{\"c\":\"#%06lx\",\"w\":%d,\"p\":[", s ? "," : "", (unsigned long)st.color, st.width);
    *j += tmp;
    for (int i = 0; i < st.count; i++) {
      int16_t *p = editDrawing.pts + (st.start + i) * 2;
      snprintf(tmp, sizeof(tmp), "%s%d,%d", i ? "," : "", p[0], p[1]);
      *j += tmp;
    }
    *j += "]}";
  }
  *j += "]}";
  return j;
}

void sendDrawing() {
  if (awaitingSend) return;
  if (!editDrawing.nStrokes) { showToast("Draw something first"); return; }
  awaitingSend = true;
  showToast("Sending...");
  toastUntil = 0;   // stays until the answer comes
  sendCommand(CMD_SEND, 0, "drawing", nullptr, drawingJson());
}

// ---------------------------------------------------------------------
// SEND: reactions and quick phrases
// ---------------------------------------------------------------------
void drawSend() {
  gfx->fillScreen(theme.bg);
  drawTitleBar("Send to your phone");
  for (int i = 0; i < 6; i++) {
    int cx = 35 + i * 50, cy = 82;
    gfx->fillCircle(cx, cy, 22, theme.card);
    drawReaction(gfx, REACTIONS[i], cx, cy, 32, theme.card);
  }
  for (int j = 0; j < settings.phraseCount; j++) {
    int x = 16 + (j % 2) * 148, y = 118 + (j / 2) * 40;
    button(gfx, x, y, 140, 32, fitText(F_BOLD, cleanText(settings.phrases[j]), 124), false);
  }
}

void enterSend() {
  page = PAGE_SEND;
  drawSend();
}

void chooseSendItem(int i) {
  if (awaitingSend || i < 0 || i >= 6 + settings.phraseCount) return;
  awaitingSend = true;
  if (i < 6) sendCommand(CMD_SEND, 0, "reaction", REACTIONS[i]);
  else sendCommand(CMD_SEND, 0, "text", settings.phrases[i - 6]);
  showToast("Sending...");
  toastUntil = 0;
}

int sendItemAt(int x, int y) {
  if (y >= 56 && y <= 108) {
    for (int i = 0; i < 6; i++) if (abs(x - (35 + i * 50)) <= 25) return i;
  }
  for (int j = 0; j < settings.phraseCount; j++) {
    int bx = 16 + (j % 2) * 148, by = 118 + (j / 2) * 40;
    if (x >= bx && x < bx + 140 && y >= by && y < by + 34) return 6 + j;
  }
  return -1;
}

// ---------------------------------------------------------------------
// Redraw whatever page is showing
// ---------------------------------------------------------------------
void redrawPage(bool animate) {
  switch (page) {
    case PAGE_HOME: drawHome(); break;
    case PAGE_LIST: drawList(); break;
    case PAGE_VIEW: if (viewLoading) drawOpening(); else renderView(animate); break;
    case PAGE_DRAW: drawEditor(); break;
    case PAGE_SEND: drawSend(); break;
  }
}

bool showingDrawing() { return page == PAGE_DRAW || (page == PAGE_VIEW && isKind("drawing")); }

// ---------------------------------------------------------------------
// Events from the network task
// ---------------------------------------------------------------------
void onSync(SyncResult *r) {
  if (!r->ok) return;
  if (!sameSettings(settings, r->settings)) {
    settings = r->settings;
    refreshTheme();
    if (!showingDrawing()) redrawPage(false);
  }

  int fresh = 0;
  long newest = 0;
  for (int i = 0; i < r->count; i++) {
    UnreadItem &it = r->items[i];
    bool known = false;
    for (int k = 0; k < unreadCount; k++) if (unread[k].id == it.id) known = true;
    if (known || (page == PAGE_VIEW && it.id == viewId)) continue;
    if (unreadCount == MAX_UNREAD) {
      for (int k = 1; k < unreadCount; k++) unread[k - 1] = unread[k];
      unreadCount--;
    }
    unread[unreadCount++] = it;
    fresh++;
    newest = it.id;
  }
  int oldServer = serverUnread;
  serverUnread = r->unread;
  if (serverUnread == 0) unreadCount = 0;

  if (fresh) {
    chimeNew();
    if (page == PAGE_HOME && !quietNow) openMessage(newest, true, false);
    else if (page == PAGE_HOME) { drawCard(); drawDock(); }
    else if (page == PAGE_LIST) { historyLoading = true; sendCommand(CMD_HISTORY, 0); }
    else if (page == PAGE_VIEW || page == PAGE_SEND) showToast(fresh == 1 ? "New message" : "New messages");
  } else if (page == PAGE_HOME && oldServer != serverUnread) {
    drawCard();
    drawDock();
  }
}

void onHistory(HistoryResult *r) {
  historyLoading = false;
  if (page != PAGE_LIST) return;
  if (!r->ok) {
    drawList();
    showToast("Could not load messages");
    return;
  }
  if (!r->older) historyCount = 0;
  for (int i = 0; i < r->count && historyCount < MAX_HISTORY; i++) history[historyCount++] = r->items[i];
  historyEnd = r->count < 20 || historyCount >= MAX_HISTORY;
  listTop = constrain(listTop, 0, max(0, historyCount - ROWS));
  drawList();
}

void onMessage(FullMessage *m) {
  if (page != PAGE_VIEW || !viewLoading || (m->ok && m->id != viewId)) {
    delete m;
    return;
  }
  viewLoading = false;
  viewMsg = m;
  renderView(true);
}

void onSent(int code) {
  awaitingSend = false;
  bool ok = code == 200;
  if (ok) chimeSent();
  if (page == PAGE_DRAW) {
    if (ok) {
      editDrawing.clear();
      goHome();
      showToast("Drawing sent");
    } else {
      drawToolbar();
      showToast("Not sent. Check Wi-Fi");
    }
  } else if (page == PAGE_SEND) {
    if (ok) {
      goHome();
      showToast("Sent");
    } else {
      drawSend();
      showToast("Not sent. Check Wi-Fi");
    }
  } else {
    showToast(ok ? "Heart sent" : "Not sent. Check Wi-Fi");
  }
}

void handleEvents() {
  Event e;
  while (xQueueReceive(eventQueue, &e, 0) == pdTRUE) {
    switch (e.type) {
      case EV_SYNC: {
        SyncResult *r = (SyncResult *)e.data;
        onSync(r);
        delete r;
        break;
      }
      case EV_HISTORY: {
        HistoryResult *r = (HistoryResult *)e.data;
        onHistory(r);
        delete r;
        break;
      }
      case EV_MESSAGE: onMessage((FullMessage *)e.data); break;
      case EV_SENT: onSent(e.code); break;
      case EV_PLAY_DONE:
        if (page == PAGE_VIEW && isKind("voice")) {
          drawVoiceFace();
          drawFooter("Play");
        }
        break;
    }
  }
}

// ---------------------------------------------------------------------
// Input per page
// ---------------------------------------------------------------------
// Dragging a finger or the stylus up/down: returns how many steps of `step` pixels it moved
int dragSteps(const TouchEvent &t, int step) {
  if (t.type == TOUCH_DOWN) { dragStartY = t.y; return 0; }
  if (t.type == TOUCH_UP || t.type == TOUCH_TAP) { dragStartY = -1; return 0; }
  if (t.type != TOUCH_MOVE || dragStartY < 0) return 0;
  int d = dragStartY - t.y;   // finger up = scroll down
  if (abs(d) < step) return 0;
  int n = d / step;
  dragStartY -= n * step;
  return n;
}

void homeInput(int black, int green, int press, TouchEvent &t) {
  if (green == 1 || press == 1) openNewest();
  if (t.type == TOUCH_TAP) {
    if (t.y >= 142 && t.y < 196) openNewest();
    else if (t.y >= 196) {
      if (t.x < 108) enterList();
      else if (t.x < 208) enterDraw();
      else enterSend();
    }
  }
  (void)black;
}

void listInput(int black, int green, int press, TouchEvent &t) {
  if (black == 1) { chimeBack(); goHome(); return; }
  if (green == 1 || press == 1) {
    if (unreadCount) openNewest();
    else if (historyCount) openMessage(history[listTop].id, !history[listTop].out, history[listTop].read);
    return;
  }
  int n = dragSteps(t, ROW_H / 2);
  if (n) scrollList(n);
  if (t.type == TOUCH_TAP) {
    if (tappedBack(t)) { chimeBack(); goHome(); return; }
    int slot = (t.y - ROW_Y) / ROW_H;
    int idx = listTop + slot;
    if (t.y >= ROW_Y && slot < ROWS && idx < historyCount) {
      HistoryItem &h = history[idx];
      openMessage(h.id, !h.out, h.read);
    }
  }
}

void viewInput(int black, int green, int press, TouchEvent &t) {
  if (black == 1) { leaveView(); return; }
  if (viewLoading || !viewMsg) return;
  bool incoming = !viewMsg->out;
  if (isKind("drawing")) {
    if (t.type == TOUCH_TAP && t.x < 80 && t.y < 44) { leaveView(); return; }
    if (press == 1 || t.type == TOUCH_TAP) renderView(true);
    if (green == 1 && incoming) sendHeart();
    return;
  }
  if (isKind("voice")) {
    if (press == 1 || green == 1) toggleVoice();
    if (t.type == TOUCH_TAP) {
      if (tappedFooterBack(t)) { leaveView(); return; }
      if (tappedFooterAction(t) || (abs(t.x - 160) < 50 && abs(t.y - 108) < 50)) toggleVoice();
    }
    if (voicePlaying && millis() - lastVoiceDraw > 250) {
      lastVoiceDraw = millis();
      drawVoiceFace();
    }
    return;
  }
  if (isKind("text")) {
    int n = dragSteps(t, LINE_H / 2);
    int ns = constrain(viewScroll + n, 0, max(0, viewLineCount - TEXT_LINES));
    if (ns != viewScroll) { viewScroll = ns; drawViewText(); }
  }
  if ((green == 1 || press == 1) && incoming) sendHeart();
  if (t.type == TOUCH_TAP) {
    if (tappedFooterBack(t)) { leaveView(); return; }
    if (tappedFooterAction(t) && incoming) sendHeart();
  }
}

void drawInput(int steps, int black, int green, int press, TouchEvent &t) {
  if (steps) {
    penColor = ((penColor + steps) % 8 + 8) % 8;
    drawToolbar();
  }
  if (press == 1) {
    penWidth = (penWidth + 1) % 4;
    drawToolbar();
  }
  if (green == 1) sendDrawing();
  if (black == 1) undoStroke();
  if (black == 2) { chimeBack(); goHome(); return; }

  switch (t.type) {
    case TOUCH_DOWN:
      if (inArea(t.x, t.y)) penDown(t.x, t.y);
      break;
    case TOUCH_MOVE:
      if (inArea(t.x, t.y)) penMove(t.x, t.y);
      break;
    case TOUCH_UP:
      stroking = false;
      break;
    case TOUCH_TAP:
      if (stroking) { stroking = false; break; }
      if (t.y < AREA_Y + 4) {
        if (t.x < 48) { chimeBack(); goHome(); }
        else if (t.x < SWATCH_X0 + 7 * SWATCH_STEP + 9) {
          penColor = constrain((t.x - SWATCH_X0 + SWATCH_STEP / 2) / SWATCH_STEP, 0, 7);
          drawToolbar();
        }
        else if (t.x < SIZE_X + 14) { penWidth = (penWidth + 1) % 4; drawToolbar(); }
        else if (t.x < 260) undoStroke();
        else sendDrawing();
      } else if (inArea(t.x, t.y)) {
        penDown(t.x, t.y);   // a single dot
        stroking = false;
      }
      break;
    default: break;
  }
}

void sendInput(int black, int green, int press, TouchEvent &t) {
  if (black == 1) { chimeBack(); goHome(); return; }
  if (green == 1 || press == 1) chooseSendItem(0);   // a heart
  if (t.type == TOUCH_TAP) {
    if (tappedBack(t)) { chimeBack(); goHome(); return; }
    chooseSendItem(sendItemAt(t.x, t.y));
  }
}

// ---------------------------------------------------------------------
// Wi-Fi + upload over Wi-Fi (OTA)
// ---------------------------------------------------------------------
void startWifi() {
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.setSleep(false);   // steadier Wi-Fi: uploads over Wi-Fi time out less
  WiFi.setHostname("message-screen");
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  textCenter(gfx, F_TEXT, SCREEN_W / 2, 126, "Connecting to Wi-Fi...", theme.mute, theme.bg);
  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 15000) delay(200);
  Serial.printf("Wi-Fi: %s\n", WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString().c_str() : "not connected");

  configTzTime("EET-2EEST,M3.5.0/3,M10.5.0/4", "pool.ntp.org", "time.google.com");

  ArduinoOTA.setHostname("message-screen");
  ArduinoOTA.setPassword(OTA_PASSWORD);
  ArduinoOTA.onStart([]() {
    // pausing the network task gently (not suspending it) keeps the Wi-Fi stack free for the upload
    otaActive = true;
    voiceStop = true;
    gfx->fillScreen(theme.bg);
    textCenter(gfx, F_TEXT, SCREEN_W / 2, 104, "Updating...", theme.ink, theme.bg);
    pill(gfx, 40, 124, SCREEN_W - 80, 12, theme.card);
  });
  ArduinoOTA.onProgress([](unsigned int done, unsigned int total) {
    int w = (SCREEN_W - 80) * done / total;
    pill(gfx, 40, 124, max(w, 12), 12, theme.accent);
  });
  ArduinoOTA.onError([](ota_error_t e) {
    Serial.printf("OTA error %u\n", e);
    otaActive = false;
    redrawPage(false);
  });
  ArduinoOTA.begin();
}

// ---------------------------------------------------------------------
// Setup + loop
// ---------------------------------------------------------------------
void setup() {
  Serial.begin(115200);
  delay(200);
  pinMode(LED_GREEN, OUTPUT);
  startInput();

  prefs.begin("screen", false);
  volume = prefs.getInt("volume", 40);
  voiceVolume = volume;

  gfx->begin();
  refreshTheme();
  gfx->fillScreen(theme.bg);

  // the clock buffer is taken first, before Wi-Fi uses the memory
  clockCanvas = new Arduino_Canvas(CLOCK_W, CLOCK_H, gfx, CLOCK_X, CLOCK_Y);
  clockCanvas->begin(GFX_SKIP_OUTPUT_BEGIN);

  startSound();
  startWifi();
  startNetwork();
  refreshTheme();
  goHome();
}

void loop() {
  ArduinoOTA.handle();
  handleEvents();

  // clock, date and quiet hours
  struct tm t;
  if (localNow(t)) {
    int minute = t.tm_hour * 60 + t.tm_min;
    if (minute != lastMinute) {
      lastMinute = minute;
      bool q = inQuietHours();
      if (q != quietNow) {
        refreshTheme();
        if (!showingDrawing()) redrawPage(false);
      } else if (page == PAGE_HOME) {
        drawClock();
      }
      if (t.tm_yday != lastDay) {
        lastDay = t.tm_yday;
        if (page == PAGE_HOME) drawDate();
      }
    }
  }
  if (page == PAGE_HOME && (online != lastOnline || (!online && lastSyncCode != shownCode))) drawStatus();

  // the green light: blinks while something is unread (stays on in quiet hours)
  bool anyUnread = unreadCount > 0 || serverUnread > 0;
  if (anyUnread && quietNow) {
    if (!ledOn) { ledOn = true; digitalWrite(LED_GREEN, HIGH); }
  } else if (anyUnread) {
    if (millis() - lastLed > 600) { ledOn = !ledOn; digitalWrite(LED_GREEN, ledOn); lastLed = millis(); }
  } else if (ledOn) {
    ledOn = false;
    digitalWrite(LED_GREEN, LOW);
  }

  // input
  int steps = takeEncoderSteps();
  int black = readButton(btnBlack), green = readButton(btnGreen), press = readButton(btnEnc);
  TouchEvent te = touch.poll();

  if (page == PAGE_DRAW) {
    drawInput(steps, black, green, press, te);
  } else {
    if (steps) changeVolume(steps);   // like a phone: the encoder is the volume
    switch (page) {
      case PAGE_HOME: homeInput(black, green, press, te); break;
      case PAGE_LIST: listInput(black, green, press, te); break;
      case PAGE_VIEW: viewInput(black, green, press, te); break;
      case PAGE_SEND: sendInput(black, green, press, te); break;
      default: break;
    }
  }

  // the volume bar goes away after a moment; the new volume is remembered
  if (volumeShownUntil && millis() > volumeShownUntil) {
    volumeShownUntil = 0;
    prefs.putInt("volume", volume);
    if (page != PAGE_DRAW) redrawPage(false);
  }

  // the toast goes away by redrawing what was under it
  if (toastUntil && millis() > toastUntil) {
    toastUntil = 0;
    if (page == PAGE_DRAW) {
      drawToolbar();
      gfx->fillRect(AREA_X, AREA_Y, AREA_W, 16, hex565(DRAW_BG));
      paintDrawing(editDrawing, AREA_X, AREA_Y, AREA_SCALE, false);
    } else if (page == PAGE_HOME) {
      drawStatus();
      drawClock();
    } else {
      redrawPage(false);
    }
  }
}
