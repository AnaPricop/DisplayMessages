# Ecranul de mesaje

Un pupitru din lemn cu ecran tactil (ESP32 + ILI9341) care primește de pe telefon texte, desene și vocale.

- `supabase/` – tabelele și funcțiile din Supabase
- `web/` – aplicația de pe telefon (React + TypeScript + Vite, instalabilă ca PWA)
- `firmware/ecran/` – codul pentru ESP32

## Etapa 2: mesaje text

### 1. Supabase (o singură dată)
SQL Editor → New query → lipești tot `supabase/schema.sql` → Run.
Folosim același proiect ca la detector; tabelele sunt noi (`screens`, `screen_messages`).

### 2. Aplicația pe Vercel
1. Pui repo-ul pe GitHub.
2. Vercel → Add New → Project → alegi repo-ul.
3. **Root Directory: `web`**.
4. Environment Variables, aceleași valori ca la detector:
   - `VITE_SUPABASE_URL`
   - `VITE_SUPABASE_ANON_KEY` (cheia publishable, niciodată `sb_secret_…`)
5. Deploy. Deschizi linkul pe telefon → Share → Add to Home Screen.

### 3. Prima pornire în aplicație
Intri cu același cont ca la detector → **Creează ecranul** → ⚙️ Setări → **Copiază** cheia ecranului.

### 4. Ecranul (ESP32)
1. În `firmware/ecran/` copiezi `secrete.exemplu.h` ca `secrete.h` și îl completezi (Wi-Fi, parola OTA, Supabase, cheia ecranului).
   `secrete.h` e în `.gitignore`, nu ajunge pe GitHub.
2. Arduino IDE: deschizi `firmware/ecran/ecran.ino`.
   - Librării: GFX Library for Arduino, XPT2046_Touchscreen, ArduinoJson (v7)
   - Tools → Board: ESP32 Dev Module
   - Tools → Partition Scheme: **Minimal SPIFFS (1.9MB APP with OTA)**
   - Tools → Port: **ecran-mesaje at 192.168.x.x** (upload prin Wi-Fi)
3. Upload. Parola cerută e `OTA_PAROLA` din `secrete.h`.

## Cum se folosește
| Pe ecran | Ce face |
|---|---|
| Vine un mesaj | sună, LED-ul verde clipește, mesajul apare |
| Verde / encoder apăsat / „Am citit” | marchează citit → pe telefon apare „Văzut la …” |
| Negru | înapoi la Acasă, mesajul rămâne necitit |
| Encoder rotit | derulează un mesaj lung |

## Pini
Ecran: CS 5, DC 2, RST 4, MOSI 23, SCK 18, MISO 19 · Touch: CLK 14, DIN 13, DO 35, CS 33, IRQ 34 ·
Amplificator: BCLK 26, LRC 25, DIN 22 · Buton negru 21, verde 15, LED 17 · Encoder CLK 32, DT 27, SW 16
