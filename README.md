# Display Messages

A small wooden desk box with a touch screen (ESP32 + 2.8" ILI9341) that gets texts, drawings and voice notes from a phone, and sends drawings, reactions and quick phrases back.

- `supabase/` – tables, functions and the voice storage bucket
- `web/` – the phone app (React + TypeScript + Vite, installable as a PWA)
- `firmware/screen/` – the ESP32 code

## What it does

**From the phone:** text, drawings (replayed on the screen stroke by stroke), voice notes up to 60 s, reactions.
**From the screen:** drawings made with the stylus, six reactions, six quick phrases you set in the app.
**Settings in the app:** screen colours, quick phrases, quiet hours (no sounds, dimmer screen).
**On the screen:** the encoder sets the volume, like the buttons on a phone.

## Setup

### 1. Supabase
SQL Editor → New query → paste all of `supabase/schema.sql` → Run.
Run it again after every update: it only adds what is missing and never deletes data.

Create your account: Authentication → Users → Add user → Create new user (tick *Auto Confirm User*).
Then turn off public sign-ups: Authentication → Sign In / Providers → *Allow new users to sign up* off.

### 2. The app on Vercel
1. Vercel → Add New → Project → pick this repo.
2. **Root Directory: `web`**.
3. Environment Variables:
   - `VITE_SUPABASE_URL` – `https://<project-id>.supabase.co`
   - `VITE_SUPABASE_ANON_KEY` – the **publishable** key (never `sb_secret_…`)
4. Deploy. In Supabase → Authentication → URL Configuration, set the Site URL to the Vercel link.
5. On the phone: open the link → Share → Add to Home Screen.

### 3. First start in the app
Sign in → **Create the screen** → Settings (gear) → **Copy** the device key.

### 4. The screen (ESP32)
1. In `firmware/screen/` copy `secrets.example.h` as `secrets.h` and fill it in.
   `secrets.h` is in `.gitignore` and never goes to GitHub.
   `OTA_PASSWORD` must match the password already on the board, or the Wi-Fi upload is refused.
2. Arduino IDE → open `firmware/screen/screen.ino`.
   - Libraries: **GFX Library for Arduino**, **XPT2046_Touchscreen**, **ArduinoJson** (v7)
   - Tools → Board: ESP32 Dev Module
   - Tools → Partition Scheme: **Minimal SPIFFS (1.9MB APP with OTA)**
   - Tools → Port: the network port of the screen (`message-screen at 192.168.x.x`)
3. Upload.

## Using the screen

| Control | Everywhere except Draw | In Draw |
|---|---|---|
| Encoder turn | volume (a bar shows on the left) | pen colour |
| Encoder press | open the newest message / replay / play | pen size |
| Green button | open the newest message, send a heart back, play | send the drawing |
| Black button | back | undo (hold 2 s: leave) |
| Stylus | tap buttons, drag lists and long messages up and down | draw, tap a colour |

A new message chimes, blinks the green light and opens by itself when the screen is on Home.
During quiet hours it stays silent, the light stays on instead of blinking, and the colours dim.

## Pins

| Part | Pins |
|---|---|
| Display | CS 5, DC 2, RST 4, MOSI 23, SCK 18, MISO 19 |
| Touch | CLK 14, DIN 13, DO 35, CS 33, IRQ 34 |
| Amplifier (MAX98357A) | BCLK 26, LRC 25, DIN 22 |
| Buttons and light | black 21, green 15, LED 17 (220 Ω) |
| Encoder | CLK 32, DT 27, SW 16 |

## How it fits together

- The app writes to `screen_messages` directly (row level security: only the owner of a screen).
- The screen has no account. It calls `screen_*` functions with its device key: `screen_sync` every 3.5 s,
  `screen_history`, `screen_get`, `screen_drawing`, `screen_mark_read`, `screen_send`.
- Voice notes are 16 kHz mono WAV files in the private `voice` bucket. The app saves a long-lived signed
  link in the message, and the screen streams the sound from it straight to the speaker.
- Drawings are stored as strokes in a 320 × 240 space, so they look the same on the phone and the screen.
- The screen text uses smooth Rubik fonts made by `tools/make_fonts.py` (`firmware/screen/fonts.h`).
