// Data shared by the screen (core 1) and the network task (core 0).
#pragma once
#include <Arduino.h>
#include <time.h>
#include "config.h"

struct Settings {
  char name[41] = "My screen";
  int wallpaper = 0;
  char phrases[6][41] = {"Miss you", "Love you", "Call me?", "Good night", "Good morning", "I'm home"};
  int phraseCount = 6;
  bool quiet = true;
  int quietFrom = 23;
  int quietTo = 7;
  int volume = 40;
};

static bool sameSettings(const Settings &a, const Settings &b) {
  if (strcmp(a.name, b.name) || a.wallpaper != b.wallpaper || a.phraseCount != b.phraseCount || a.quiet != b.quiet ||
      a.quietFrom != b.quietFrom || a.quietTo != b.quietTo || a.volume != b.volume)
    return false;
  for (int i = 0; i < a.phraseCount; i++) if (strcmp(a.phrases[i], b.phrases[i])) return false;
  return true;
}

// A message the phone sent that is not read yet (short preview)
struct UnreadItem {
  long id;
  char kind[10];
  char body[124];
  time_t at;
};

// One row in the message list
struct HistoryItem {
  long id;
  bool out;       // true = sent from the screen
  bool read;
  char kind[10];
  char body[84];
  time_t at;
};

struct SyncResult {
  bool ok = false;
  Settings settings;
  int unread = 0;
  int count = 0;
  UnreadItem items[10];
};

struct HistoryResult {
  bool ok = false;
  bool older = false;   // true = page appended after the current list
  int count = 0;
  HistoryItem items[20];
};

struct FullMessage {
  bool ok = false;
  long id = 0;
  bool out = false;
  char kind[10] = "";
  String body;
  String audio;
  int ms = 0;
  time_t at = 0;
};

// A drawing in memory: strokes pointing into one list of x,y points (320 x 240 space)
struct Stroke {
  uint16_t start;   // index of the first point
  uint16_t count;   // number of points
  uint32_t color;   // 0xRRGGBB
  uint8_t width;
};

struct DrawingBuf {
  Stroke *strokes;
  int16_t *pts;     // x0,y0,x1,y1,...
  int maxStrokes, maxPoints;
  int nStrokes = 0, nPoints = 0;

  void clear() { nStrokes = 0; nPoints = 0; }
  bool beginStroke(uint32_t color, uint8_t width) {
    if (nStrokes >= maxStrokes || nPoints >= maxPoints) return false;
    strokes[nStrokes] = {(uint16_t)nPoints, 0, color, width};
    nStrokes++;
    return true;
  }
  bool addPoint(int16_t x, int16_t y) {
    if (!nStrokes || nPoints >= maxPoints) return false;
    pts[nPoints * 2] = x;
    pts[nPoints * 2 + 1] = y;
    nPoints++;
    strokes[nStrokes - 1].count++;
    return true;
  }
  void dropEmptyLast() {
    if (nStrokes && strokes[nStrokes - 1].count == 0) nStrokes--;
  }
  void undo() {
    if (!nStrokes) return;
    nStrokes--;
    nPoints = strokes[nStrokes].start;
  }
};

// ---- Messages between the two cores ----
enum CommandType : uint8_t { CMD_READ, CMD_HISTORY, CMD_OPEN, CMD_SEND, CMD_PLAY };
struct Command {
  CommandType type;
  long id;          // message id (READ, OPEN) or "before" id (HISTORY)
  char kind[10];    // SEND
  char *body;       // SEND, heap, freed by the network task
  String *payload;  // SEND (drawing JSON) or PLAY (audio link), heap, freed by the network task
};

enum EventType : uint8_t { EV_SYNC, EV_HISTORY, EV_MESSAGE, EV_SENT, EV_PLAY_DONE };
struct Event {
  EventType type;
  int code;         // HTTP code for EV_SENT
  void *data;       // SyncResult*, HistoryResult*, FullMessage* (deleted by the receiver)
};

// Turns "2026-12-17T18:01:02.123+00:00" into a UTC time
static long daysFromCivil(int y, int m, int d) {
  y -= m <= 2;
  long era = (y >= 0 ? y : y - 399) / 400;
  long yoe = y - era * 400;
  long doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + doe - 719468;
}

static time_t parseIsoTime(const char *s) {
  int Y, M, D, h, mi, sec;
  if (!s || sscanf(s, "%d-%d-%dT%d:%d:%d", &Y, &M, &D, &h, &mi, &sec) != 6) return 0;
  time_t t = (time_t)daysFromCivil(Y, M, D) * 86400 + h * 3600 + mi * 60 + sec;
  // time zone at the end: Z, +hh:mm or -hh:mm
  const char *p = s + 19;
  while (*p && *p != '+' && *p != '-' && *p != 'Z') p++;
  if (*p == '+' || *p == '-') {
    int oh = 0, om = 0;
    sscanf(p + 1, "%d:%d", &oh, &om);
    long off = oh * 3600L + om * 60L;
    t += (*p == '+') ? -off : off;
  }
  return t;
}
