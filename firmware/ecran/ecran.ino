// =====================================================================
//  Ecranul de mesaje - etapa 2: mesaje text de pe telefon
//
//  - Acasa: ceas mare, data, cate mesaje noi ai
//  - Cand vine un mesaj: sunet, LED-ul verde clipeste, mesajul apare pe ecran
//  - Butonul VERDE (sau "Am citit" pe ecran) = citit -> telefonul vede "Vazut"
//  - Butonul NEGRU = inapoi la Acasa (mesajul ramane necitit)
//  - Encoderul rotit = derulezi un mesaj lung
//  - Upload prin Wi-Fi (OTA) ramane activ
//
//  Librarii: "GFX Library for Arduino", "XPT2046_Touchscreen", "ArduinoJson" (v7).
//  Datele secrete stau in secrete.h (vezi secrete.exemplu.h). Nu-l urca pe GitHub.
// =====================================================================

#include <Arduino_GFX_Library.h>
#include <SPI.h>
#include <XPT2046_Touchscreen.h>
#include <driver/i2s.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoOTA.h>
#include <ArduinoJson.h>
#include <time.h>
#include "secrete.h"   // WIFI_NUME, WIFI_PAROLA, OTA_PAROLA, SUPABASE_URL, SUPABASE_KEY, CHEIE_ECRAN

// ---- Pini (ca la test_complet) ----
#define TFT_SCK   18
#define TFT_MOSI  23
#define TFT_MISO  19
#define TFT_CS     5
#define TFT_DC     2
#define TFT_RST    4
#define T_CLK     14
#define T_DIN     13
#define T_DO      35
#define T_CS      33
#define T_IRQ     34
#define I2S_BCLK  26
#define I2S_LRC   25
#define I2S_DIN   22
#define BTN_NEGRU 21
#define BTN_VERDE 15
#define LED_VERDE 17
#define ENC_CLK   32
#define ENC_DT    27
#define ENC_SW    16

// ---- Structuri (sus, ca Arduino IDE sa le vada inainte de functii) ----
struct Buton {
  int pin;
  bool apasat = false;
  unsigned long cand = 0;
  bool lungRaportat = false;
};

struct Mesaj {
  long id;
  char tip[12];
  char text[1100];
  char ora[6];     // "21:40", cand a fost trimis
};

Buton negru{BTN_NEGRU}, verde{BTN_VERDE}, encSw{ENC_SW};

// ---- Culori (aceleasi ca in aplicatie) ----
#define RGB(r, g, b) ((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3))
const uint16_t C_FUNDAL   = RGB(15, 15, 18);
const uint16_t C_CARD     = RGB(32, 32, 40);
const uint16_t C_TEXT     = RGB(242, 242, 245);
const uint16_t C_ESTOMPAT = RGB(154, 154, 166);
const uint16_t C_VERDE    = RGB(33, 196, 107);
const uint16_t C_ROSU     = RGB(229, 72, 77);
const uint16_t C_LUMINA   = RGB(143, 208, 255);

// ---- Ecran + touch ----
const int ROTATIE = 3;
Arduino_DataBus *bus = new Arduino_ESP32SPI(TFT_DC, TFT_CS, TFT_SCK, TFT_MOSI, TFT_MISO, VSPI);
Arduino_GFX *gfx = new Arduino_ILI9341(bus, TFT_RST, ROTATIE);
SPIClass touchSPI(HSPI);
XPT2046_Touchscreen ts(T_CS);
bool schimbaAxe = false;
float ax = 0.08864, bx = -21.57;
float ay = 0.06932, by = -24.64;
const int APASARE_MIN = 150;

// ---- Stare ----
enum Ecran { ACASA, MESAJ };
Ecran ecran = ACASA;
const int MAX_NECITITE = 6;
Mesaj necitite[MAX_NECITITE];
int nrNecitite = 0;
int derulare = 0;            // primul rand afisat din mesaj
int volum = 35;
volatile bool online = false;

QueueHandle_t coadaPrimite;  // retea -> ecran: mesaje noi
QueueHandle_t coadaCitite;   // ecran -> retea: id-uri citite
TaskHandle_t taskRetea = nullptr;

// ================= Sunet =================
const int RATE = 16000;

void pornesteSunet() {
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
  i2s_pin_config_t pini;
  memset(&pini, 0, sizeof(pini));
  pini.mck_io_num = I2S_PIN_NO_CHANGE;
  pini.bck_io_num = I2S_BCLK;
  pini.ws_io_num = I2S_LRC;
  pini.data_out_num = I2S_DIN;
  pini.data_in_num = I2S_PIN_NO_CHANGE;
  i2s_driver_install(I2S_NUM_0, &cfg, 0, NULL);
  i2s_set_pin(I2S_NUM_0, &pini);
  i2s_zero_dma_buffer(I2S_NUM_0);
}

void nota(float frecv, int ms) {
  static int16_t buf[256];
  int total = RATE * ms / 1000;
  float amp = 32000.0f * volum / 100.0f;
  float faza = 0, pas = 2.0f * PI * frecv / RATE;
  int facut = 0;
  while (facut < total) {
    int n = min(256, total - facut);
    for (int i = 0; i < n; i++) {
      int poz = facut + i;
      float env = 1.0f;
      if (poz < 120) env = poz / 120.0f;
      if (total - poz < 400) env = (total - poz) / 400.0f;   // stingere lina, ca un clopotel
      buf[i] = (int16_t)(sinf(faza) * amp * env);
      faza += pas;
      if (faza > 2.0f * PI) faza -= 2.0f * PI;
    }
    size_t scris;
    i2s_write(I2S_NUM_0, buf, n * sizeof(int16_t), &scris, portMAX_DELAY);
    facut += n;
  }
}

void sunetMesajNou() { nota(784, 110); nota(1175, 220); }
void sunetCitit()    { nota(1047, 70); }
void sunetInapoi()   { nota(523, 60); }

// ================= Butoane =================
int citeste(Buton &b) {
  bool jos = digitalRead(b.pin) == LOW;
  unsigned long acum = millis();
  if (jos && !b.apasat && acum - b.cand > 30) {
    b.apasat = true; b.cand = acum; b.lungRaportat = false;
  } else if (jos && b.apasat && !b.lungRaportat && acum - b.cand > 2000) {
    b.lungRaportat = true;
    return 2;
  } else if (!jos && b.apasat && acum - b.cand > 30) {
    b.apasat = false;
    bool eraLung = b.lungRaportat;
    b.cand = acum;
    if (!eraLung) return 1;
  }
  return 0;
}

// ================= Text =================
// Fontul ecranului nu are diacritice: le inlocuim (pe telefon raman cu diacritice)
String faraDiacritice(const char *s) {
  String o;
  const uint8_t *p = (const uint8_t *)s;
  while (*p) {
    uint8_t c = *p;
    if (c < 0x80) { if (c != '\r') o += (char)c; p++; continue; }
    uint32_t cp = 0; int n = 1;
    if ((c & 0xE0) == 0xC0 && p[1]) { cp = ((c & 0x1F) << 6) | (p[1] & 0x3F); n = 2; }
    else if ((c & 0xF0) == 0xE0 && p[1] && p[2]) { cp = ((c & 0x0F) << 12) | ((p[1] & 0x3F) << 6) | (p[2] & 0x3F); n = 3; }
    else if ((c & 0xF8) == 0xF0 && p[1] && p[2] && p[3]) { cp = 0x1F600; n = 4; }
    switch (cp) {
      case 0x103: case 0xE2: case 0xE0: case 0xE1: o += 'a'; break;
      case 0x102: case 0xC2: case 0xC0: case 0xC1: o += 'A'; break;
      case 0xEE: case 0xED: o += 'i'; break;
      case 0xCE: case 0xCD: o += 'I'; break;
      case 0x219: case 0x15F: o += 's'; break;
      case 0x218: case 0x15E: o += 'S'; break;
      case 0x21B: case 0x163: o += 't'; break;
      case 0x21A: case 0x162: o += 'T'; break;
      case 0xE9: case 0xE8: o += 'e'; break;
      case 0xC9: case 0xC8: o += 'E'; break;
      case 0xF3: case 0xF6: o += 'o'; break;
      case 0xFA: case 0xFC: o += 'u'; break;
      case 0x201E: case 0x201C: case 0x201D: case 0xAB: case 0xBB: o += '"'; break;
      case 0x2018: case 0x2019: o += '\''; break;
      case 0x2013: case 0x2014: o += '-'; break;
      case 0x2026: o += "..."; break;
      case 0x2764: o += "<3"; break;
      default: if (n == 4) o += "*"; else if (n == 3 && cp >= 0xFE00 && cp <= 0xFE0F) {} else o += '?';
    }
    p += n;
  }
  return o;
}

// Imparte textul in randuri de cel mult maxCar caractere, fara sa taie cuvintele
int imparteRanduri(const String &t, int maxCar, String *out, int maxR) {
  int n = 0, i = 0, L = t.length();
  while (i <= L && n < maxR) {
    int nl = t.indexOf('\n', i);
    int sf = nl < 0 ? L : nl;
    String par = t.substring(i, sf);
    i = sf + 1;
    if (par.length() == 0) { if (nl >= 0) out[n++] = ""; if (nl < 0) break; continue; }
    int j = 0;
    while (j < (int)par.length() && n < maxR) {
      int rest = par.length() - j;
      if (rest <= maxCar) { out[n++] = par.substring(j); break; }
      int taiere = par.lastIndexOf(' ', j + maxCar);
      if (taiere <= j) taiere = j + maxCar;
      out[n++] = par.substring(j, taiere);
      j = taiere;
      while (j < (int)par.length() && par[j] == ' ') j++;
    }
    if (nl < 0) break;
  }
  return n;
}

void textCentrat(const String &t, int y, int marime, uint16_t cul) {
  gfx->setTextSize(marime);
  gfx->setTextColor(cul);
  int w = t.length() * 6 * marime;
  gfx->setCursor((gfx->width() - w) / 2, y);
  gfx->print(t);
}

// ================= Ecranul Acasa =================
const char *ZILE[] = {"duminica", "luni", "marti", "miercuri", "joi", "vineri", "sambata"};
const char *LUNI[] = {"ianuarie", "februarie", "martie", "aprilie", "mai", "iunie", "iulie",
                      "august", "septembrie", "octombrie", "noiembrie", "decembrie"};
int ultimMinut = -1, ultimNecitite = -1;
bool ultimOnline = false;
bool trebuieRedesenat = true;

void butonPastila(int x, int y, int w, int h, uint16_t fundal, const String &t, uint16_t cul) {
  gfx->fillRoundRect(x, y, w, h, h / 2, fundal);
  gfx->setTextSize(2);
  gfx->setTextColor(cul);
  gfx->setCursor(x + (w - (int)t.length() * 12) / 2, y + (h - 16) / 2);
  gfx->print(t);
}

void deseneazaAcasa(bool tot) {
  struct tm t;
  bool areOra = getLocalTime(&t, 0);
  int minut = areOra ? t.tm_hour * 60 + t.tm_min : -2;
  bool on = online;

  if (tot) gfx->fillScreen(C_FUNDAL);

  // starea retelei, sus-dreapta
  if (tot || on != ultimOnline) {
    gfx->fillRect(gfx->width() - 90, 6, 90, 16, C_FUNDAL);
    gfx->fillCircle(gfx->width() - 76, 13, 4, on ? C_VERDE : C_ROSU);
    gfx->setTextSize(1);
    gfx->setTextColor(C_ESTOMPAT);
    gfx->setCursor(gfx->width() - 66, 10);
    gfx->print(on ? "conectat" : "offline");
    ultimOnline = on;
  }

  // ceasul si data
  if (tot || minut != ultimMinut) {
    gfx->fillRect(0, 40, gfx->width(), 100, C_FUNDAL);
    char ora[6];
    if (areOra) snprintf(ora, sizeof(ora), "%02d:%02d", t.tm_hour, t.tm_min);
    else strcpy(ora, "--:--");
    textCentrat(ora, 48, 7, C_TEXT);
    if (areOra) {
      char data[40];
      snprintf(data, sizeof(data), "%s, %d %s", ZILE[t.tm_wday], t.tm_mday, LUNI[t.tm_mon]);
      textCentrat(data, 116, 2, C_ESTOMPAT);
    }
    ultimMinut = minut;
  }

  // pastila cu mesajele noi
  if (tot || nrNecitite != ultimNecitite) {
    gfx->fillRect(0, 168, gfx->width(), 60, C_FUNDAL);
    if (nrNecitite > 0) {
      String t2 = nrNecitite == 1 ? "1 mesaj nou" : String(nrNecitite) + " mesaje noi";
      butonPastila(40, 176, 240, 44, C_VERDE, t2, C_FUNDAL);
    } else {
      butonPastila(40, 176, 240, 44, C_CARD, "Niciun mesaj nou", C_ESTOMPAT);
    }
    ultimNecitite = nrNecitite;
  }
}

// ================= Ecranul Mesaj =================
const int RANDURI_VIZIBILE = 7;
const int CAR_PE_RAND = 22;
String randuri[60];
int nrRanduri = 0;

void pregatesteMesaj() {
  String t = faraDiacritice(necitite[0].text);
  nrRanduri = imparteRanduri(t, CAR_PE_RAND, randuri, 60);
  derulare = 0;
}

void deseneazaTextMesaj() {
  gfx->fillRoundRect(12, 40, 296, 156, 14, C_CARD);
  gfx->setTextSize(2);
  gfx->setTextColor(C_TEXT);
  for (int k = 0; k < RANDURI_VIZIBILE && derulare + k < nrRanduri; k++) {
    gfx->setCursor(24, 54 + k * 20);
    gfx->print(randuri[derulare + k]);
  }
  // semne de derulare
  if (derulare > 0) gfx->fillTriangle(292, 50, 298, 58, 286, 58, C_ESTOMPAT);
  if (derulare + RANDURI_VIZIBILE < nrRanduri) gfx->fillTriangle(286, 180, 298, 180, 292, 188, C_ESTOMPAT);
}

void deseneazaMesaj() {
  gfx->fillScreen(C_FUNDAL);
  gfx->setTextSize(2);
  gfx->setTextColor(C_TEXT);
  gfx->setCursor(16, 14);
  String titlu = "Mesaj nou";
  if (nrNecitite > 1) titlu += " (" + String(nrNecitite) + ")";
  gfx->print(titlu);
  gfx->setTextSize(1);
  gfx->setTextColor(C_ESTOMPAT);
  gfx->setCursor(gfx->width() - 46, 18);
  gfx->print(necitite[0].ora);
  deseneazaTextMesaj();
  butonPastila(70, 204, 180, 30, C_VERDE, "Am citit", C_FUNDAL);
  gfx->setTextSize(1);
  gfx->setTextColor(C_ESTOMPAT);
  gfx->setCursor(14, 215);
  gfx->print("negru:");
  gfx->setCursor(14, 225);
  gfx->print("inapoi");
}

void deschideMesaj() {
  if (nrNecitite == 0) return;
  ecran = MESAJ;
  pregatesteMesaj();
  deseneazaMesaj();
}

void mergiAcasa() {
  ecran = ACASA;
  deseneazaAcasa(true);
}

void marcheazaCitit() {
  if (nrNecitite == 0) return;
  long id = necitite[0].id;
  xQueueSend(coadaCitite, &id, 0);
  for (int i = 1; i < nrNecitite; i++) necitite[i - 1] = necitite[i];
  nrNecitite--;
  sunetCitit();
  if (nrNecitite > 0) deschideMesaj();
  else mergiAcasa();
}

// ================= Touch: doar atingeri scurte (tap) =================
void laEcran(TS_Point p, int &x, int &y) {
  float a = schimbaAxe ? p.y : p.x;
  float b = schimbaAxe ? p.x : p.y;
  x = constrain((int)(ax * a + bx), 0, gfx->width() - 1);
  y = constrain((int)(ay * b + by), 0, gfx->height() - 1);
  if (ROTATIE == 3) { x = gfx->width() - 1 - x; y = gfx->height() - 1 - y; }
}

int atinseConsecutiv = 0;
bool tapTrimis = false;
unsigned long ultimaCitireTouch = 0, ultimaAtingere = 0;

// intoarce true o singura data pe atingere, cu pozitia in x, y
bool tap(int &x, int &y) {
  if (millis() - ultimaCitireTouch < 10) return false;
  ultimaCitireTouch = millis();
  TS_Point p = ts.getPoint();
  bool valid = !(p.x == 0 && p.y == 0) && p.z > APASARE_MIN && p.z < 4000;
  if (!valid) {
    if (millis() - ultimaAtingere > 60) { atinseConsecutiv = 0; tapTrimis = false; }
    return false;
  }
  ultimaAtingere = millis();
  if (++atinseConsecutiv < 4 || tapTrimis) return false;
  tapTrimis = true;
  laEcran(p, x, y);
  return true;
}

// ================= Retea (ruleaza pe celalalt nucleu) =================
int apeleazaOData(const char *functie, const String &corp, String &raspuns) {
  if (WiFi.status() != WL_CONNECTED) return -1;
  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  http.setTimeout(8000);
  String baza = SUPABASE_URL;
  baza.trim();
  if (baza.endsWith("/")) baza.remove(baza.length() - 1);
  if (baza.endsWith("/rest/v1")) baza.remove(baza.length() - 8);
  if (!http.begin(client, baza + "/rest/v1/rpc/" + functie)) return -2;
  http.addHeader("Content-Type", "application/json");
  http.addHeader("apikey", SUPABASE_KEY);
  if (strncmp(SUPABASE_KEY, "eyJ", 3) == 0) http.addHeader("Authorization", String("Bearer ") + SUPABASE_KEY);
  int cod = http.POST(corp);
  raspuns = http.getString();
  http.end();
  return cod;
}

int apeleazaSupabase(const char *functie, const String &corp, String &raspuns) {
  int cod = apeleazaOData(functie, corp, raspuns);
  if (cod < 0 && WiFi.status() == WL_CONNECTED) {
    delay(300);
    cod = apeleazaOData(functie, corp, raspuns);
  }
  return cod;
}

// zile de la 1 ianuarie 1970 pana la o data (pentru ora din Supabase, care vine in UTC)
long zileDinCivil(int y, int m, int d) {
  y -= m <= 2;
  long era = (y >= 0 ? y : y - 399) / 400;
  long yoe = y - era * 400;
  long doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + doe - 719468;
}

void taskRetea_(void *) {
  long ultimId = 0;
  static Mesaj m;   // static: nu incape comod pe stiva task-ului
  for (;;) {
    // 1. trimitem ce s-a citit
    long idCitit;
    while (xQueueReceive(coadaCitite, &idCitit, 0) == pdTRUE) {
      String r;
      int cod = apeleazaSupabase("screen_mark_read",
                                 String("{\"p_key\":\"") + CHEIE_ECRAN + "\",\"p_id\":" + idCitit + "}", r);
      Serial.printf("Citit %ld -> %d\n", idCitit, cod);
    }

    // 2. cerem mesajele noi
    if (WiFi.status() == WL_CONNECTED) {
      String r;
      int cod = apeleazaSupabase("screen_pull",
                                 String("{\"p_key\":\"") + CHEIE_ECRAN + "\",\"p_after\":" + ultimId + "}", r);
      online = cod == 200;
      if (cod == 200) {
        JsonDocument doc;
        if (!deserializeJson(doc, r)) {
          for (JsonObject o : doc.as<JsonArray>()) {
            memset(&m, 0, sizeof(m));
            m.id = o["id"] | 0L;
            strlcpy(m.tip, o["kind"] | "text", sizeof(m.tip));
            strlcpy(m.text, o["body"] | "", sizeof(m.text));
            // ora trimiterii, in ora Romaniei: "2026-12-05T19:40:12.34+00:00"
            const char *creat = o["created_at"] | "";
            int an, luna, zi, h, mi, sec;
            if (sscanf(creat, "%d-%d-%dT%d:%d:%d", &an, &luna, &zi, &h, &mi, &sec) == 6) {
              time_t utc = (time_t)zileDinCivil(an, luna, zi) * 86400 + h * 3600 + mi * 60 + sec;
              struct tm loc;
              localtime_r(&utc, &loc);   // fusul orar al Romaniei e setat de configTzTime
              snprintf(m.ora, sizeof(m.ora), "%02d:%02d", loc.tm_hour, loc.tm_min);
            }
            if (m.id > ultimId) ultimId = m.id;
            xQueueSend(coadaPrimite, &m, pdMS_TO_TICKS(1000));
          }
        }
      } else {
        Serial.printf("screen_pull -> %d %s\n", cod, r.c_str());
      }
    } else {
      online = false;
    }
    vTaskDelay(pdMS_TO_TICKS(4000));
  }
}

// ================= Wi-Fi + OTA =================
void pornesteWifi() {
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.setHostname("ecran-mesaje");
  WiFi.begin(WIFI_NUME, WIFI_PAROLA);
  unsigned long start = millis();
  textCentrat("Ma conectez la Wi-Fi...", 112, 2, C_ESTOMPAT);
  while (WiFi.status() != WL_CONNECTED && millis() - start < 15000) delay(200);
  Serial.printf("Wi-Fi: %s\n", WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString().c_str() : "nu");

  configTzTime("EET-2EEST,M3.5.0/3,M10.5.0/4", "pool.ntp.org", "time.google.com");

  ArduinoOTA.setHostname("ecran-mesaje");
  ArduinoOTA.setPassword(OTA_PAROLA);
  ArduinoOTA.onStart([]() {
    if (taskRetea) vTaskSuspend(taskRetea);
    gfx->fillScreen(C_FUNDAL);
    textCentrat("Se actualizeaza...", 90, 2, C_TEXT);
    gfx->drawRoundRect(40, 130, gfx->width() - 80, 16, 8, C_TEXT);
  });
  ArduinoOTA.onProgress([](unsigned int gata, unsigned int total) {
    int w = (gfx->width() - 84) * gata / total;
    gfx->fillRoundRect(42, 132, max(w, 12), 12, 6, C_VERDE);
  });
  ArduinoOTA.onError([](ota_error_t e) {
    Serial.printf("OTA eroare %u\n", e);
    if (taskRetea) vTaskResume(taskRetea);
    trebuieRedesenat = true;
  });
  ArduinoOTA.begin();
}

// ================= Setup + loop =================
int ultimCLK;
unsigned long ultimLed = 0;
bool stareLed = false;

void setup() {
  Serial.begin(115200);
  delay(200);
  pinMode(BTN_NEGRU, INPUT_PULLUP);
  pinMode(BTN_VERDE, INPUT_PULLUP);
  pinMode(ENC_SW, INPUT_PULLUP);
  pinMode(ENC_CLK, INPUT_PULLUP);
  pinMode(ENC_DT, INPUT_PULLUP);
  pinMode(LED_VERDE, OUTPUT);
  pinMode(T_IRQ, INPUT);
  ultimCLK = digitalRead(ENC_CLK);

  gfx->begin();
  gfx->fillScreen(C_FUNDAL);
  touchSPI.begin(T_CLK, T_DO, T_DIN, T_CS);
  ts.begin(touchSPI);
  ts.setRotation(1);
  pornesteSunet();

  coadaPrimite = xQueueCreate(3, sizeof(Mesaj));
  coadaCitite = xQueueCreate(8, sizeof(long));

  pornesteWifi();
  xTaskCreatePinnedToCore(taskRetea_, "retea", 12288, nullptr, 1, &taskRetea, 0);

  mergiAcasa();
}

void loop() {
  ArduinoOTA.handle();

  // mesaje noi de la task-ul de retea
  static Mesaj nou;
  if (xQueueReceive(coadaPrimite, &nou, 0) == pdTRUE) {
    bool dejaAvem = false;
    for (int i = 0; i < nrNecitite; i++) if (necitite[i].id == nou.id) dejaAvem = true;
    if (!dejaAvem) {
      if (nrNecitite == MAX_NECITITE) {   // plin: renuntam la cel mai vechi de pe ecran (ramane necitit pe telefon)
        for (int i = 1; i < nrNecitite; i++) necitite[i - 1] = necitite[i];
        nrNecitite--;
      }
      necitite[nrNecitite++] = nou;
      sunetMesajNou();
      if (ecran == ACASA) deschideMesaj();
      else if (nrNecitite > 1) deseneazaMesaj();   // actualizam "(2)" din titlu
    }
  }

  // LED-ul clipeste cat ai mesaje necitite
  if (nrNecitite > 0) {
    if (millis() - ultimLed > 600) { stareLed = !stareLed; digitalWrite(LED_VERDE, stareLed); ultimLed = millis(); }
  } else if (stareLed) {
    stareLed = false; digitalWrite(LED_VERDE, LOW);
  }

  // encoder
  int clk = digitalRead(ENC_CLK);
  if (clk != ultimCLK && clk == LOW) {
    int dir = digitalRead(ENC_DT) != clk ? 1 : -1;
    if (ecran == MESAJ) {
      int nouD = constrain(derulare + dir, 0, max(0, nrRanduri - RANDURI_VIZIBILE));
      if (nouD != derulare) { derulare = nouD; deseneazaTextMesaj(); }
    }
  }
  ultimCLK = clk;

  int v = citeste(verde), n = citeste(negru), e = citeste(encSw);
  int x, y;
  bool atins = tap(x, y);

  if (ecran == ACASA) {
    if (v == 1 || e == 1 || (atins && y > 160)) { if (nrNecitite > 0) deschideMesaj(); }
    if (trebuieRedesenat) { deseneazaAcasa(true); trebuieRedesenat = false; }
    else deseneazaAcasa(false);
  } else {
    if (v == 1 || e == 1 || (atins && y > 196 && x > 60 && x < 260)) marcheazaCitit();
    else if (n == 1) { sunetInapoi(); mergiAcasa(); }
    if (trebuieRedesenat) { deseneazaMesaj(); trebuieRedesenat = false; }
  }
}
