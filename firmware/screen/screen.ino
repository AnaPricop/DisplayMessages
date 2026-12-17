// =====================================================================
//  Display Messages - the screen
//
//  Home:     wallpaper, clock, the newest message, and a dock (Messages, Draw, Send)
//  Messages: everything sent both ways; open one to read it, watch it or hear it
//  Draw:     draw with the stylus and send it to the phone
//  Send:     a reaction or a quick phrase, with one tap
//
//  Controls everywhere:
//    encoder turn   = move / scroll          encoder press = open / choose
//    green button   = the main action        black button  = back
//
//  Libraries (Library Manager): "GFX Library for Arduino", "U8g2",
//  "XPT2046_Touchscreen", "ArduinoJson" (v7).
//  Board: ESP32 Dev Module, Partition Scheme: Minimal SPIFFS (1.9MB APP with OTA).
//  Secrets live in secrets.h (copy secrets.example.h). Never commit it.
// =====================================================================

#include <ArduinoOTA.h>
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

UnreadItem unread[MAX_UNREAD];
int unreadCount = 0;     // known locally, oldest first
int serverUnread = 0;    // what the database says

HistoryItem history[MAX_HISTORY];
int historyCount = 0;
bool historyLoading = false, historyEnd = false;
int listSel = 0, listTop = 0;

FullMessage *viewMsg = nullptr;
long viewId = 0;
bool viewLoading = false;
int viewScroll = 0;
String viewLines[40];
int viewLineCount = 0;
bool voiceRequested = false;
unsigned long lastVoiceDraw = 0;

int homeFocus = 1;       // 0 card, 1 messages, 2 draw, 3 send
int sendFocus = 0;

Stroke editStrokes[EDIT_MAX_STROKES];
int16_t editPoints[EDIT_MAX_POINTS * 2];
DrawingBuf editDrawing{editStrokes, editPoints, EDIT_MAX_STROKES, EDIT_MAX_POINTS};
int penColor = 0, penWidth = 1;
bool stroking = false;

bool awaitingSend = false;
unsigned long toastUntil = 0;

int lastMinute = -1, lastDay = -1;
bool lastOnline = false;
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
  float amp = 30000.0f * settings.volume / 100.0f;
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

bool canChime() { return !quietNow && !voicePlaying && settings.volume > 0; }
void chimeNew()  { if (canChime()) { tone16(784, 110); tone16(1175, 220); } }
void chimeSent() { if (canChime()) { tone16(1047, 70); tone16(1568, 140); } }
void chimeBack() { if (canChime()) tone16(523, 45); }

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

// "20:01" today, "Yesterday 20:01", or "Mon 20:01"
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
  applyTheme(settings.wallpaper, quietNow);
}

// ---------------------------------------------------------------------
// Toast: a small note at the top that disappears by itself
// ---------------------------------------------------------------------
void redrawPage(bool animate);

void showToast(const String &msg) {
  useFont(gfx, F_BOLD);
  int w = min(300, textWidth(gfx, msg) + 32);
  int x = (SCREEN_W - w) / 2;
  pill(gfx, x, 6, w, 28, theme.light ? hex565(0x16161A) : hex565(0xFFFFFF));
  textCenter(gfx, SCREEN_W / 2, 25, msg, theme.light ? hex565(0xFFFFFF) : hex565(0x16161A));
  toastUntil = millis() + 1800;
}

// ---------------------------------------------------------------------
// Header used by the inner pages
// ---------------------------------------------------------------------
void drawHeader(const String &title, const String &right) {
  gfx->fillRect(0, 0, SCREEN_W, 36, theme.bg);
  iconBack(gfx, 16, 18, theme.ink);
  useFont(gfx, F_TITLE);
  textAt(gfx, 32, 25, title, theme.ink);
  if (right.length()) {
    useFont(gfx, F_SMALL);
    textAt(gfx, SCREEN_W - 12 - textWidth(gfx, right), 24, right, theme.mute);
  }
}

// ---------------------------------------------------------------------
// HOME
// ---------------------------------------------------------------------
void drawStatus() {
  paintWallpaper(gfx, 0, 0, SCREEN_W, 24);
  useFont(gfx, F_SMALL);
  textAt(gfx, 12, 17, fitText(gfx, cleanText(settings.name), 200), theme.mute);
  int x = SCREEN_W - 14;
  gfx->fillCircle(x, 12, 4, online ? hex565(LED_ON_COLOR) : hex565(0xE5484D));
  if (quietNow) {   // a little moon: quiet hours
    gfx->fillCircle(x - 18, 12, 6, theme.mute);
    gfx->fillCircle(x - 15, 9, 5, hex565(mixHex(theme.top, theme.bottom, 12 * 255 / 239)));
  }
  lastOnline = online;
}

void drawClock() {
  struct tm t;
  char hm[6] = "--:--";
  if (localNow(t)) snprintf(hm, sizeof(hm), "%02d:%02d", t.tm_hour, t.tm_min);
  paintWallpaper(clockCanvas, CLOCK_X, CLOCK_Y, CLOCK_W, CLOCK_H, CLOCK_X, CLOCK_Y);
  useFont(clockCanvas, F_CLOCK);
  textCenter(clockCanvas, CLOCK_W / 2, 58, hm, theme.ink);
  clockCanvas->flush();
}

void drawDate() {
  paintWallpaper(gfx, 0, 96, SCREEN_W, 30);
  struct tm t;
  if (!localNow(t)) return;
  useFont(gfx, F_TEXT);
  String d = String(DAYS[t.tm_wday]) + ", " + t.tm_mday + " " + MONTHS[t.tm_mon];
  textCenter(gfx, SCREEN_W / 2, 117, d, theme.mute);
}

void drawCard() {
  paintWallpaper(gfx, 8, 128, SCREEN_W - 16, 56);
  bool focused = homeFocus == 0;
  gfx->fillRoundRect(16, 134, 288, 46, 14, theme.card);
  if (focused) {
    gfx->drawRoundRect(13, 131, 294, 52, 16, theme.accent);
    gfx->drawRoundRect(14, 132, 292, 50, 15, theme.accent);
  }
  if (unreadCount == 0) {
    useFont(gfx, F_TEXT);
    textCenter(gfx, SCREEN_W / 2, 162, serverUnread > 0 ? "New messages" : "No new messages", theme.mute);
    return;
  }
  UnreadItem &u = unread[unreadCount - 1];
  gfx->fillCircle(40, 157, 14, theme.bg);
  kindIcon(gfx, u.kind, u.body, 40, 157, theme.accent, theme.bg);
  String title = !strcmp(u.kind, "text") ? "New message" : describe(u.kind, u.body);
  if (!strcmp(u.kind, "drawing")) title = "New drawing";
  if (!strcmp(u.kind, "voice")) title = "New voice note";
  String when = whenText(u.at);
  useFont(gfx, F_SMALL);
  int ww = textWidth(gfx, when);
  textAt(gfx, 292 - ww, 153, when, theme.mute);
  useFont(gfx, F_BOLD);
  textAt(gfx, 62, 153, fitText(gfx, title, 220 - ww), theme.ink);
  useFont(gfx, F_SMALL);
  String sub = !strcmp(u.kind, "text") ? cleanText(u.body) : String("Tap to open");
  if (unreadCount > 1) sub = String("+") + (unreadCount - 1) + "  " + sub;
  textAt(gfx, 62, 171, fitText(gfx, sub, 226), theme.mute);
}

const int DOCK_X[3] = {72, 160, 248};
const char *DOCK_LABELS[3] = {"Messages", "Draw", "Send"};

void drawDock() {
  paintWallpaper(gfx, 0, 186, SCREEN_W, SCREEN_H - 186);
  for (int i = 0; i < 3; i++) {
    int cx = DOCK_X[i], cy = 206;
    bool f = homeFocus == i + 1;
    gfx->fillCircle(cx, cy, 19, f ? theme.accent : theme.card);
    uint16_t ic = f ? theme.onAccent : theme.ink;
    if (i == 0) iconList(gfx, cx, cy, ic);
    if (i == 1) iconPen(gfx, cx, cy, ic);
    if (i == 2) iconHeart(gfx, cx, cy, ic);
    useFont(gfx, F_TINY);
    textCenter(gfx, cx, 236, DOCK_LABELS[i], theme.ink);
  }
  if (serverUnread > 0) {
    int bx = DOCK_X[0] + 15, by = 192;
    gfx->fillCircle(bx, by, 8, hex565(0xE5484D));
    useFont(gfx, F_TINY);
    textCenter(gfx, bx, by + 4, serverUnread > 9 ? "9+" : String(serverUnread), hex565(0xFFFFFF));
  }
}

void drawHome() {
  paintWallpaper(gfx, 0, 0, SCREEN_W, SCREEN_H);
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
const int ROW_H = 40, ROW_Y = 38, ROWS = 5;

void drawRow(int idx, int slot) {
  int y = ROW_Y + slot * ROW_H;
  gfx->fillRect(0, y, SCREEN_W, ROW_H, theme.bg);
  if (idx >= historyCount) return;
  HistoryItem &h = history[idx];
  bool sel = idx == listSel;
  if (sel) gfx->fillRoundRect(6, y + 1, 308, ROW_H - 2, 12, theme.card);
  gfx->fillCircle(28, y + 20, 14, sel ? theme.bg : theme.card);
  kindIcon(gfx, h.kind, h.body, 28, y + 20, h.out ? theme.mute : theme.accent, sel ? theme.bg : theme.card);
  useFont(gfx, F_TEXT);
  textAt(gfx, 52, y + 18, fitText(gfx, describe(h.kind, h.body), 236), theme.ink);
  useFont(gfx, F_SMALL);
  String sub = String(h.out ? "Sent from here" : "From your phone") + "  " + whenText(h.at);
  textAt(gfx, 52, y + 34, fitText(gfx, sub, 236), theme.mute);
  if (!h.out && !h.read) gfx->fillCircle(302, y + 20, 5, theme.accent);
}

void drawList() {
  gfx->fillScreen(theme.bg);
  drawHeader("Messages", historyLoading ? "loading..." : "");
  if (!historyCount) {
    useFont(gfx, F_TEXT);
    textCenter(gfx, SCREEN_W / 2, 130, historyLoading ? "Loading..." : "Nothing here yet", theme.mute);
    return;
  }
  for (int s = 0; s < ROWS; s++) drawRow(listTop + s, s);
}

void enterList() {
  page = PAGE_LIST;
  historyCount = 0;
  listSel = listTop = 0;
  historyEnd = false;
  historyLoading = true;
  drawList();
  sendCommand(CMD_HISTORY, 0);
}

void moveListSelection(int steps) {
  if (!historyCount) return;
  int old = listSel, oldTop = listTop;
  listSel = constrain(listSel + steps, 0, historyCount - 1);
  if (listSel < listTop) listTop = listSel;
  if (listSel >= listTop + ROWS) listTop = listSel - ROWS + 1;
  if (listTop != oldTop) {
    for (int s = 0; s < ROWS; s++) drawRow(listTop + s, s);
  } else if (old != listSel) {
    drawRow(old, old - listTop);
    drawRow(listSel, listSel - listTop);
  }
  // near the end: fetch older messages
  if (listSel >= historyCount - 2 && !historyEnd && !historyLoading && historyCount < MAX_HISTORY) {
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

void openMessage(long id, bool incoming, bool isRead) {
  if (page != PAGE_VIEW) viewReturn = page;
  page = PAGE_VIEW;
  viewId = id;
  viewLoading = true;
  viewScroll = 0;
  voiceRequested = false;
  if (viewMsg) { delete viewMsg; viewMsg = nullptr; }
  gfx->fillScreen(theme.bg);
  useFont(gfx, F_TEXT);
  textCenter(gfx, SCREEN_W / 2, 126, "Opening...", theme.mute);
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

void drawFooter(bool withHeart, const char *mainLabel) {
  gfx->fillRect(0, 196, SCREEN_W, 44, theme.bg);
  pill(gfx, 16, 202, 96, 30, theme.card);
  useFont(gfx, F_BOLD);
  textCenter(gfx, 64, 222, "Back", theme.ink);
  if (withHeart || mainLabel) {
    pill(gfx, 192, 202, 112, 30, theme.accent);
    if (mainLabel) {
      textCenter(gfx, 248, 222, mainLabel, theme.onAccent);
    } else {
      heartShape(gfx, 222, 215, 4.5f, theme.onAccent);
      textAt(gfx, 236, 222, "Heart", theme.onAccent);
    }
  }
}

void drawViewText() {
  gfx->fillRect(0, 38, SCREEN_W, 158, theme.bg);
  useFont(gfx, F_TEXT);
  for (int k = 0; k < 7 && viewScroll + k < viewLineCount; k++) {
    textAt(gfx, 16, 60 + k * 22, viewLines[viewScroll + k], theme.ink);
  }
  if (viewScroll > 0) gfx->fillTriangle(300, 44, 306, 52, 294, 52, theme.mute);
  if (viewScroll + 7 < viewLineCount) gfx->fillTriangle(294, 186, 306, 186, 300, 194, theme.mute);
}

void drawVoiceFace() {
  gfx->fillRect(0, 38, SCREEN_W, 158, theme.bg);
  gfx->fillCircle(160, 104, 40, theme.accent);
  if (voicePlaying) iconPause(gfx, 160, 104, 30, theme.onAccent);
  else iconPlay(gfx, 162, 104, 30, theme.onAccent);
  int total = max(1, viewMsg ? viewMsg->ms : 1);
  long pos = voicePlaying ? min((long)total, (long)voicePosMs) : 0;
  pill(gfx, 40, 162, 240, 6, theme.card);
  if (pos > 0) pill(gfx, 40, 162, max(6, (int)(240L * pos / total)), 6, theme.accent);
  useFont(gfx, F_SMALL);
  char buf[24];
  long shown = voicePlaying ? pos : total;
  snprintf(buf, sizeof(buf), "%ld:%02ld", shown / 60000, (shown / 1000) % 60);
  textCenter(gfx, 160, 188, buf, theme.mute);
}

void renderView(bool animate) {
  if (!viewMsg || !viewMsg->ok) {
    gfx->fillScreen(theme.bg);
    drawHeader("Message", "");
    useFont(gfx, F_TEXT);
    textCenter(gfx, SCREEN_W / 2, 120, "Could not open this message", theme.mute);
    drawFooter(false, nullptr);
    return;
  }
  bool incoming = !viewMsg->out;
  String title = incoming ? "From your phone" : "Sent from here";

  if (isKind("drawing")) {
    gfx->fillScreen(hex565(DRAW_BG));
    paintDrawing(viewDrawing, 0, 0, 1.0f, animate);
    // a visible way out, top left (the black button works too)
    gfx->fillCircle(20, 20, 15, hex565(0x2A2A33));
    iconBack(gfx, 19, 20, hex565(0xFFFFFF));
    return;
  }
  gfx->fillScreen(theme.bg);
  drawHeader(title, whenText(viewMsg->at));
  if (isKind("voice")) {
    drawVoiceFace();
    drawFooter(false, voicePlaying ? "Stop" : "Play");
  } else if (isKind("reaction")) {
    drawReaction(gfx, viewMsg->body.c_str(), 160, 104, 112, theme.bg);
    useFont(gfx, F_TITLE);
    textCenter(gfx, 160, 186, describe("reaction", viewMsg->body.c_str()), theme.ink);
    drawFooter(incoming, nullptr);
  } else {
    useFont(gfx, F_TEXT);
    viewLineCount = wrapText(gfx, cleanText(viewMsg->body.c_str()), 288, viewLines, 40);
    drawViewText();
    drawFooter(incoming, nullptr);
  }
}

void toggleVoice() {
  if (!viewMsg || !isKind("voice")) return;
  if (voicePlaying) {
    voiceStop = true;
  } else if (viewMsg->audio.length()) {
    voiceVolume = settings.volume;
    voiceRequested = true;
    sendCommand(CMD_PLAY, 0, nullptr, nullptr, new String(viewMsg->audio));
    voicePlaying = true;   // shown at once; the network task confirms
  }
  drawVoiceFace();
  drawFooter(false, voicePlaying ? "Stop" : "Play");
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

void drawToolbar() {
  gfx->fillRect(0, 0, SCREEN_W, AREA_Y, hex565(0x0B0B0D));
  uint16_t ink = hex565(0xE8E8EE), mute = hex565(0x8A8A96);
  iconBack(gfx, 12, 12, ink);
  gfx->fillCircle(44, 12, 8, hex565(PEN_COLORS[penColor]));
  gfx->drawCircle(44, 12, 10, ink);
  int r = max(1, (int)(PEN_WIDTHS[penWidth] * AREA_SCALE / 2));
  gfx->fillCircle(72, 12, r, ink);
  useFont(gfx, F_TINY);
  textAt(gfx, 90, 15, "turn: colour", mute);
  pill(gfx, 200, 3, 52, 18, hex565(0x2A2A33));
  textCenter(gfx, 226, 15, "Undo", ink);
  pill(gfx, 258, 3, 56, 18, hex565(LED_ON_COLOR));
  textCenter(gfx, 286, 15, "Send", hex565(0x0B0B0D));
}

void drawEditor() {
  gfx->fillScreen(hex565(0x0B0B0D));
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

void drawFull() {
  showToast("The drawing is full");
}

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
int sendItems() { return 6 + settings.phraseCount; }

void drawSendItem(int i) {
  bool f = sendFocus == i;
  if (i < 6) {
    int cx = 35 + i * 50, cy = 76;
    gfx->fillCircle(cx, cy, 25, theme.bg);
    gfx->fillCircle(cx, cy, 22, f ? theme.accent : theme.card);
    drawReaction(gfx, REACTIONS[i], cx, cy, 34, f ? theme.accent : theme.card);
    return;
  }
  int j = i - 6;
  int x = 12 + (j % 2) * 152, y = 112 + (j / 2) * 42;
  gfx->fillRect(x - 2, y - 2, 148, 38, theme.bg);
  pill(gfx, x, y, 144, 34, f ? theme.accent : theme.card);
  useFont(gfx, F_BOLD);
  textCenter(gfx, x + 72, y + 22, fitText(gfx, cleanText(settings.phrases[j]), 130), f ? theme.onAccent : theme.ink);
}

void drawSend() {
  gfx->fillScreen(theme.bg);
  drawHeader("Send to your phone", "");
  for (int i = 0; i < sendItems(); i++) drawSendItem(i);
}

void enterSend() {
  page = PAGE_SEND;
  sendFocus = constrain(sendFocus, 0, sendItems() - 1);
  drawSend();
}

void chooseSendItem(int i) {
  if (awaitingSend || i < 0 || i >= sendItems()) return;
  awaitingSend = true;
  if (i < 6) sendCommand(CMD_SEND, 0, "reaction", REACTIONS[i]);
  else sendCommand(CMD_SEND, 0, "text", settings.phrases[i - 6]);
  showToast("Sending...");
  toastUntil = 0;
}

int sendItemAt(int x, int y) {
  if (y >= 48 && y <= 104) {
    for (int i = 0; i < 6; i++) if (abs(x - (35 + i * 50)) <= 25) return i;
  }
  for (int j = 0; j < settings.phraseCount; j++) {
    int bx = 12 + (j % 2) * 152, by = 112 + (j / 2) * 42;
    if (x >= bx && x < bx + 144 && y >= by && y < by + 34) return 6 + j;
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
    case PAGE_VIEW:
      if (viewLoading) {
        gfx->fillScreen(theme.bg);
        useFont(gfx, F_TEXT);
        textCenter(gfx, SCREEN_W / 2, 126, "Opening...", theme.mute);
      } else {
        renderView(animate);
      }
      break;
    case PAGE_DRAW: drawEditor(); break;
    case PAGE_SEND: drawSend(); break;
  }
}

// ---------------------------------------------------------------------
// Events from the network task
// ---------------------------------------------------------------------
void onSync(SyncResult *r) {
  if (!r->ok) {
    if (page == PAGE_HOME && online != lastOnline) drawStatus();
    return;
  }
  bool settingsChanged = !sameSettings(settings, r->settings);
  if (settingsChanged) {
    settings = r->settings;
    refreshTheme();
    if (page != PAGE_DRAW && !(page == PAGE_VIEW && isKind("drawing"))) redrawPage(false);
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
  } else if (page == PAGE_HOME && (oldServer != serverUnread)) {
    drawCard();
    drawDock();
  }
  if (page == PAGE_HOME && online != lastOnline) drawStatus();
}

void onHistory(HistoryResult *r) {
  historyLoading = false;
  if (page != PAGE_LIST) return;
  if (!r->ok) {
    drawList();
    showToast("Could not load messages");
    return;
  }
  if (!r->older) {
    historyCount = 0;
    listSel = min(listSel, max(0, r->count - 1));
  }
  for (int i = 0; i < r->count && historyCount < MAX_HISTORY; i++) history[historyCount++] = r->items[i];
  historyEnd = r->count < 20 || historyCount >= MAX_HISTORY;
  listTop = constrain(listTop, 0, max(0, historyCount - ROWS));
  if (listSel < listTop) listTop = listSel;
  if (listSel >= listTop + ROWS) listTop = listSel - ROWS + 1;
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
        voiceRequested = false;
        if (page == PAGE_VIEW && isKind("voice")) {
          drawVoiceFace();
          drawFooter(false, "Play");
        }
        break;
    }
  }
}

// ---------------------------------------------------------------------
// Input per page
// ---------------------------------------------------------------------
void activateHome(int focus) {
  switch (focus) {
    case 0: openNewest(); break;
    case 1: enterList(); break;
    case 2: enterDraw(); break;
    case 3: enterSend(); break;
  }
}

void homeInput(int steps, int black, int green, int press, TouchEvent &t) {
  if (steps) {
    homeFocus = ((homeFocus + steps) % 4 + 4) % 4;
    drawCard();
    drawDock();
  }
  if (press == 1) activateHome(homeFocus);
  if (green == 1) {
    if (unreadCount || serverUnread) openNewest();
    else activateHome(homeFocus);
  }
  if (t.type == TOUCH_TAP) {
    if (t.y >= 130 && t.y < 186) activateHome(0);
    else if (t.y >= 186) {
      for (int i = 0; i < 3; i++) if (abs(t.x - DOCK_X[i]) < 40) activateHome(i + 1);
    }
  }
  (void)black;
}

void listInput(int steps, int black, int green, int press, TouchEvent &t) {
  if (steps) moveListSelection(steps);
  if ((press == 1 || green == 1) && listSel < historyCount) {
    HistoryItem &h = history[listSel];
    openMessage(h.id, !h.out, h.read);
    return;
  }
  if (black == 1) { chimeBack(); goHome(); return; }
  if (t.type == TOUCH_TAP) {
    if (t.y < 36 && t.x < 120) { chimeBack(); goHome(); return; }
    int slot = (t.y - ROW_Y) / ROW_H;
    int idx = listTop + slot;
    if (t.y >= ROW_Y && slot < ROWS && idx < historyCount) {
      listSel = idx;
      HistoryItem &h = history[idx];
      openMessage(h.id, !h.out, h.read);
    }
  }
}

void viewInput(int steps, int black, int green, int press, TouchEvent &t) {
  if (black == 1) { leaveView(); return; }
  if (viewLoading || !viewMsg) return;
  bool incoming = !viewMsg->out;
  if (isKind("drawing")) {
    if (t.type == TOUCH_TAP && t.x < 60 && t.y < 60) { leaveView(); return; }
    if (press == 1 || t.type == TOUCH_TAP) renderView(true);
    if (green == 1 && incoming) sendHeart();
    return;
  }
  if (isKind("voice")) {
    if (press == 1 || green == 1) toggleVoice();
    if (t.type == TOUCH_TAP) {
      if (t.y < 36 && t.x < 120) { leaveView(); return; }
      if (t.y >= 200 && t.x < 120) { leaveView(); return; }
      if ((t.y >= 200 && t.x > 180) || (abs(t.x - 160) < 50 && abs(t.y - 104) < 50)) toggleVoice();
    }
    if (voicePlaying && millis() - lastVoiceDraw > 250) {
      lastVoiceDraw = millis();
      drawVoiceFace();
    }
    return;
  }
  if (steps && isKind("text")) {
    int ns = constrain(viewScroll + steps, 0, max(0, viewLineCount - 7));
    if (ns != viewScroll) { viewScroll = ns; drawViewText(); }
  }
  if ((green == 1 || press == 1) && incoming) sendHeart();
  if (t.type == TOUCH_TAP) {
    if ((t.y < 36 && t.x < 120) || (t.y >= 200 && t.x < 120)) { leaveView(); return; }
    if (t.y >= 200 && t.x > 180 && incoming) sendHeart();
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
        if (t.x < 30) { chimeBack(); goHome(); }
        else if (t.x >= 196 && t.x < 254) undoStroke();
        else if (t.x >= 254) sendDrawing();
        else if (t.x >= 30 && t.x < 60) { penColor = (penColor + 1) % 8; drawToolbar(); }
        else if (t.x >= 60 && t.x < 86) { penWidth = (penWidth + 1) % 4; drawToolbar(); }
      } else if (inArea(t.x, t.y)) {
        penDown(t.x, t.y);   // a single dot
        stroking = false;
      }
      break;
    default: break;
  }
}

void sendInput(int steps, int black, int green, int press, TouchEvent &t) {
  if (steps) {
    int old = sendFocus;
    sendFocus = ((sendFocus + steps) % sendItems() + sendItems()) % sendItems();
    drawSendItem(old);
    drawSendItem(sendFocus);
  }
  if (press == 1 || green == 1) chooseSendItem(sendFocus);
  if (black == 1) { chimeBack(); goHome(); return; }
  if (t.type == TOUCH_TAP) {
    if (t.y < 36 && t.x < 120) { chimeBack(); goHome(); return; }
    int i = sendItemAt(t.x, t.y);
    if (i >= 0) {
      int old = sendFocus;
      sendFocus = i;
      drawSendItem(old);
      drawSendItem(i);
      chooseSendItem(i);
    }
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
  useFont(gfx, F_TEXT);
  textCenter(gfx, SCREEN_W / 2, 126, "Connecting to Wi-Fi...", theme.ink);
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
    gfx->fillScreen(hex565(0x16161A));
    useFont(gfx, F_TEXT);
    textCenter(gfx, SCREEN_W / 2, 100, "Updating...", hex565(0xFFFFFF));
    gfx->drawRoundRect(40, 124, SCREEN_W - 80, 16, 8, hex565(0xFFFFFF));
  });
  ArduinoOTA.onProgress([](unsigned int done, unsigned int total) {
    int w = (SCREEN_W - 84) * done / total;
    gfx->fillRoundRect(42, 126, max(w, 12), 12, 6, hex565(LED_ON_COLOR));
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

  gfx->begin();
  refreshTheme();
  paintWallpaper(gfx, 0, 0, SCREEN_W, SCREEN_H);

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
        if (page != PAGE_DRAW && !(page == PAGE_VIEW && isKind("drawing"))) redrawPage(false);
      } else if (page == PAGE_HOME) {
        drawClock();
      }
      if (t.tm_yday != lastDay) {
        lastDay = t.tm_yday;
        if (page == PAGE_HOME) drawDate();
      }
    }
  }
  if (page == PAGE_HOME && online != lastOnline) drawStatus();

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

  switch (page) {
    case PAGE_HOME: homeInput(steps, black, green, press, te); break;
    case PAGE_LIST: listInput(steps, black, green, press, te); break;
    case PAGE_VIEW: viewInput(steps, black, green, press, te); break;
    case PAGE_DRAW: drawInput(steps, black, green, press, te); break;
    case PAGE_SEND: sendInput(steps, black, green, press, te); break;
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
