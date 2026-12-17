// Copy this file as "secrets.h" (same folder) and fill it in.
// secrets.h is in .gitignore: it never goes to GitHub.
#pragma once

#define WIFI_SSID      "your_wifi_name"
#define WIFI_PASSWORD  "your_wifi_password"

// Password for uploading over Wi-Fi (Arduino IDE asks for it).
// Must match the one already on the board, or the next Wi-Fi upload is refused.
#define OTA_PASSWORD   "choose-a-password"

// Supabase -> Project Settings -> API Keys
#define SUPABASE_URL   "https://xxxxxxxxxxxx.supabase.co"
#define SUPABASE_KEY   "sb_publishable_..."   // NEVER the sb_secret_... key

// From the app: Settings -> Device key
#define DEVICE_KEY     "your_device_key"
