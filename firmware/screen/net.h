// Everything that talks to Supabase. Runs as its own task on core 0,
// so the screen never freezes while waiting for the internet.
#pragma once
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <driver/i2s.h>
#include "types.h"
#include "secrets.h"

QueueHandle_t commandQueue;   // screen -> network
QueueHandle_t eventQueue;     // network -> screen
TaskHandle_t netTask = nullptr;

volatile bool online = false;
volatile int lastSyncCode = 0;   // shown on Home when the screen is offline
int failedSyncs = 0;
volatile bool otaActive = false;   // true while a Wi-Fi upload runs: the network task waits quietly
volatile bool voicePlaying = false;
volatile bool voiceStop = false;
volatile long voicePosMs = 0;
volatile int voiceVolume = 40;

// The drawing being shown. The network task fills it only while the screen waits for EV_MESSAGE.
Stroke viewStrokes[VIEW_MAX_STROKES];
int16_t viewPoints[VIEW_MAX_POINTS * 2];
DrawingBuf viewDrawing{viewStrokes, viewPoints, VIEW_MAX_STROKES, VIEW_MAX_POINTS};

// One secure connection, kept open between requests: fewer handshakes, less work and less power
WiFiClientSecure tls;

static String baseUrl() {
  String b = SUPABASE_URL;
  b.trim();
  if (b.endsWith("/")) b.remove(b.length() - 1);
  if (b.endsWith("/rest/v1")) b.remove(b.length() - 8);
  return b;
}

static void addHeaders(HTTPClient &http) {
  http.addHeader("Content-Type", "application/json");
  http.addHeader("apikey", SUPABASE_KEY);
  if (strncmp(SUPABASE_KEY, "eyJ", 3) == 0) http.addHeader("Authorization", String("Bearer ") + SUPABASE_KEY);
}

// Calls an RPC function. With sink != nullptr the answer is streamed into it instead of kept in memory.
static int rpc(const char *fn, const String &body, String *out, Stream *sink = nullptr) {
  if (WiFi.status() != WL_CONNECTED) return -1;
  for (int attempt = 0; attempt < 2; attempt++) {
    HTTPClient http;
    http.setReuse(true);
    http.setTimeout(10000);
    if (!http.begin(tls, baseUrl() + "/rest/v1/rpc/" + fn)) return -2;
    addHeaders(http);
    int code = http.POST(body);
    if (code > 0) {
      if (sink && code == 200) http.writeToStream(sink);
      else if (out) *out = http.getString();
      http.end();
      return code;
    }
    http.end();
    tls.stop();   // the kept connection was closed by the server: open a fresh one
    delay(200);
  }
  return -3;
}

static String keyJson() { return String("{\"p_key\":\"") + DEVICE_KEY + "\""; }

// ---------------------------------------------------------------------
// Streams "rrggbb,w,x,y,x,y;rrggbb,w,..." straight into viewDrawing
class DrawingParser : public Stream {
 public:
  DrawingBuf *buf;
  int field = 0;
  long value = 0;
  bool hasValue = false;
  uint32_t color = 0;
  int width = 4;
  int16_t pendingX = 0;
  bool started = false;

  explicit DrawingParser(DrawingBuf *b) : buf(b) { buf->clear(); }

  void endField() {
    if (field == 0) {
      color = (uint32_t)value;
    } else if (field == 1) {
      width = constrain((int)value, 1, 30);
      started = buf->beginStroke(color, width);
    } else if (started) {
      if (field % 2 == 0) pendingX = value;
      else buf->addPoint(pendingX, value);
    }
    field++;
    value = 0;
    hasValue = false;
  }
  void endStroke() {
    if (hasValue || field > 0) endField();
    buf->dropEmptyLast();
    field = 0;
    started = false;
  }
  size_t write(uint8_t c) override {
    if (c == '"' || c == '\\' || c == ' ' || c == '\n' || c == '\r') return 1;
    if (c == ',') endField();
    else if (c == ';') endStroke();
    else if (field == 0) {
      int d = (c >= '0' && c <= '9') ? c - '0' : (c >= 'a' && c <= 'f') ? c - 'a' + 10 : (c >= 'A' && c <= 'F') ? c - 'A' + 10 : -1;
      if (d >= 0) { value = value * 16 + d; hasValue = true; }
    } else if (c >= '0' && c <= '9') {
      value = value * 10 + (c - '0');
      hasValue = true;
    }
    return 1;
  }
  size_t write(const uint8_t *b, size_t n) override {
    for (size_t i = 0; i < n; i++) write(b[i]);
    return n;
  }
  void finish() { if (field > 0 || hasValue) endStroke(); }
  int available() override { return 0; }
  int read() override { return -1; }
  int peek() override { return -1; }
  void flush() override {}
};

// ---------------------------------------------------------------------
// Streams a WAV file (16 kHz, mono, 16-bit) straight to the speaker
class SpeakerSink : public Stream {
 public:
  int headerLeft = 44;   // the WAV header is skipped
  size_t audioBytes = 0;
  uint8_t carry = 0;
  bool hasCarry = false;
  int16_t buf[256];

  void out(int16_t *s, int n) {
    int vol = voiceVolume;
    for (int i = 0; i < n; i++) s[i] = (int16_t)((int32_t)s[i] * vol / 100);
    size_t written;
    i2s_write(I2S_NUM_0, s, n * 2, &written, portMAX_DELAY);
  }
  size_t write(const uint8_t *b, size_t n) override {
    if (voiceStop) return 0;   // returning less than n stops the download too
    size_t i = 0;
    while (headerLeft > 0 && i < n) { headerLeft--; i++; }
    audioBytes += n - i;
    int k = 0;
    if (hasCarry && i < n) {
      buf[k++] = (int16_t)(carry | (b[i] << 8));
      i++;
      hasCarry = false;
    }
    while (i + 1 < n) {
      buf[k++] = (int16_t)(b[i] | (b[i + 1] << 8));
      i += 2;
      if (k == 256) { out(buf, k); k = 0; }
    }
    if (i < n) { carry = b[i]; hasCarry = true; }
    if (k) out(buf, k);
    voicePosMs = (long)(audioBytes / 32);   // 16 kHz x 2 bytes = 32 bytes per millisecond
    return n;
  }
  size_t write(uint8_t c) override { return write(&c, 1); }
  int available() override { return 0; }
  int read() override { return -1; }
  int peek() override { return -1; }
  void flush() override {}
};

static void playVoice(const String &url) {
  voiceStop = false;
  voicePosMs = 0;
  voicePlaying = true;
  HTTPClient http;
  http.setReuse(true);
  http.setTimeout(10000);
  if (http.begin(tls, url)) {
    int code = http.GET();
    Serial.printf("Voice -> %d\n", code);
    if (code == 200) {
      SpeakerSink sink;
      http.writeToStream(&sink);
    }
    http.end();
  }
  i2s_zero_dma_buffer(I2S_NUM_0);
  voicePlaying = false;
  Event e{EV_PLAY_DONE, 0, nullptr};
  xQueueSend(eventQueue, &e, portMAX_DELAY);
}

// ---------------------------------------------------------------------
static void doSync(long &lastId) {
  String r;
  int code = rpc("screen_sync", keyJson() + ",\"p_after\":" + lastId + "}", &r);
  online = code == 200;
  lastSyncCode = code;
  if (code == 200) {
    failedSyncs = 0;
  } else {
    tls.stop();   // start the next try with a fresh connection
    if (++failedSyncs >= 6 && WiFi.status() == WL_CONNECTED) {
      // about 20 seconds without an answer: reconnect to Wi-Fi from scratch
      Serial.println("Sync keeps failing: reconnecting Wi-Fi");
      WiFi.disconnect();
      delay(300);
      WiFi.reconnect();
      failedSyncs = 0;
    }
  }
  SyncResult *res = new SyncResult();
  if (code == 200) {
    JsonDocument doc;
    if (!deserializeJson(doc, r)) {
      res->ok = true;
      Settings &s = res->settings;
      strlcpy(s.name, doc["name"] | "My screen", sizeof(s.name));
      JsonObject st = doc["settings"];
      const char *th = st["theme"] | "ink";
      for (int i = 0; i < PALETTE_COUNT; i++) if (!strcmp(PALETTES[i].id, th)) s.theme = i;
      JsonArray ph = st["phrases"];
      if (!ph.isNull() && ph.size()) {
        s.phraseCount = 0;
        for (JsonVariant v : ph) {
          if (s.phraseCount >= 6) break;
          const char *t = v | "";
          if (*t) strlcpy(s.phrases[s.phraseCount++], t, 41);
        }
      }
      s.quiet = st["quiet"] | true;
      s.quietFrom = st["quietFrom"] | 23;
      s.quietTo = st["quietTo"] | 7;
      res->unread = doc["unread"] | 0;
      for (JsonObject o : doc["new"].as<JsonArray>()) {
        if (res->count >= 10) break;
        UnreadItem &it = res->items[res->count++];
        it.id = o["id"] | 0L;
        strlcpy(it.kind, o["kind"] | "text", sizeof(it.kind));
        strlcpy(it.body, o["body"] | "", sizeof(it.body));
        it.at = parseIsoTime(o["at"] | "");
        if (it.id > lastId) lastId = it.id;
      }
    }
  } else {
    Serial.printf("screen_sync -> %d %s\n", code, r.c_str());
  }
  Event e{EV_SYNC, code, res};
  if (xQueueSend(eventQueue, &e, pdMS_TO_TICKS(500)) != pdTRUE) delete res;
}

static void doHistory(long before) {
  String r;
  String body = keyJson() + ",\"p_limit\":20";
  if (before > 0) body += String(",\"p_before\":") + before;
  body += "}";
  int code = rpc("screen_history", body, &r);
  HistoryResult *res = new HistoryResult();
  res->older = before > 0;
  if (code == 200) {
    JsonDocument doc;
    if (!deserializeJson(doc, r)) {
      res->ok = true;
      for (JsonObject o : doc.as<JsonArray>()) {
        if (res->count >= 20) break;
        HistoryItem &it = res->items[res->count++];
        it.id = o["id"] | 0L;
        it.out = o["out"] | false;
        it.read = o["read"] | false;
        strlcpy(it.kind, o["kind"] | "text", sizeof(it.kind));
        strlcpy(it.body, o["body"] | "", sizeof(it.body));
        it.at = parseIsoTime(o["at"] | "");
      }
    }
  }
  Event e{EV_HISTORY, code, res};
  xQueueSend(eventQueue, &e, portMAX_DELAY);
}

static void doOpen(long id) {
  String r;
  int code = rpc("screen_get", keyJson() + ",\"p_id\":" + id + "}", &r);
  FullMessage *m = new FullMessage();
  if (code == 200) {
    JsonDocument doc;
    if (!deserializeJson(doc, r) && !doc.isNull()) {
      m->ok = true;
      m->id = doc["id"] | 0L;
      m->out = doc["out"] | false;
      strlcpy(m->kind, doc["kind"] | "text", sizeof(m->kind));
      m->body = (const char *)(doc["body"] | "");
      m->audio = (const char *)(doc["audio"] | "");
      m->ms = doc["ms"] | 0;
      m->at = parseIsoTime(doc["at"] | "");
    }
  }
  r = String();
  if (m->ok && !strcmp(m->kind, "drawing")) {
    DrawingParser parser(&viewDrawing);
    int c2 = rpc("screen_drawing", keyJson() + ",\"p_id\":" + id + "}", nullptr, &parser);
    parser.finish();
    Serial.printf("Drawing -> %d, %d strokes, %d points\n", c2, viewDrawing.nStrokes, viewDrawing.nPoints);
    if (c2 != 200) m->ok = false;
  }
  Event e{EV_MESSAGE, code, m};
  xQueueSend(eventQueue, &e, portMAX_DELAY);
}

static void doSend(Command &c) {
  // the request is built with ArduinoJson so quotes in phrases are escaped properly
  String body;
  {
    JsonDocument doc;
    doc["p_key"] = DEVICE_KEY;
    doc["p_kind"] = c.kind;
    if (c.body) doc["p_body"] = c.body;
    serializeJson(doc, body);
  }
  if (c.payload) {   // the drawing JSON is already built: add it by hand
    body.remove(body.length() - 1);
    body += ",\"p_payload\":";
    body += *c.payload;
    body += "}";
  }
  String r;
  int code = rpc("screen_send", body, &r);
  Serial.printf("screen_send %s -> %d %s\n", c.kind, code, code == 200 ? "" : r.c_str());
  Event e{EV_SENT, code, nullptr};
  xQueueSend(eventQueue, &e, portMAX_DELAY);
}

static void netLoop(void *) {
  tls.setInsecure();
  long lastId = 0;
  unsigned long lastSync = 0;
  bool first = true;
  for (;;) {
    if (otaActive) {
      vTaskDelay(pdMS_TO_TICKS(200));
      continue;
    }
    Command c;
    unsigned long since = millis() - lastSync;
    TickType_t wait = first || since >= SYNC_EVERY_MS ? 0 : pdMS_TO_TICKS(SYNC_EVERY_MS - since);
    if (xQueueReceive(commandQueue, &c, wait) == pdTRUE) {
      switch (c.type) {
        case CMD_READ: {
          String r;
          int code = rpc("screen_mark_read", keyJson() + ",\"p_id\":" + c.id + "}", &r);
          Serial.printf("Read %ld -> %d\n", c.id, code);
          break;
        }
        case CMD_HISTORY: doHistory(c.id); break;
        case CMD_OPEN: doOpen(c.id); break;
        case CMD_SEND: doSend(c); break;
        case CMD_PLAY: if (c.payload) playVoice(*c.payload); break;
      }
      if (c.body) free(c.body);
      if (c.payload) delete c.payload;
      continue;
    }
    if (WiFi.status() == WL_CONNECTED) {
      doSync(lastId);
      first = false;
    } else {
      online = false;
    }
    lastSync = millis();
  }
}

// ---- helpers the screen calls ----
static void sendCommand(CommandType t, long id = 0, const char *kind = nullptr, const char *body = nullptr,
                        String *payload = nullptr) {
  Command c{};
  c.type = t;
  c.id = id;
  if (kind) strlcpy(c.kind, kind, sizeof(c.kind));
  c.body = body ? strdup(body) : nullptr;
  c.payload = payload;
  if (xQueueSend(commandQueue, &c, pdMS_TO_TICKS(200)) != pdTRUE) {
    if (c.body) free(c.body);
    if (c.payload) delete c.payload;
  }
}

static void startNetwork() {
  commandQueue = xQueueCreate(8, sizeof(Command));
  eventQueue = xQueueCreate(8, sizeof(Event));
  xTaskCreatePinnedToCore(netLoop, "net", 16384, nullptr, 1, &netTask, 0);
}
