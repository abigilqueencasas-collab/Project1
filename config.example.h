#pragma once

// Copy this file to config.h and replace the placeholders locally.
// Never commit config.h or real service credentials.
#define CONFIG_GMAIL_ENABLED 1
#define CONFIG_TELEGRAM_ENABLED 1
#define CONFIG_DISCORD_ENABLED 1
#define CONFIG_WHATSAPP_ENABLED 0

// Telegram Bot API
#define SECRET_TG_BOT_TOKEN "YOUR_TELEGRAM_BOT_TOKEN"
#define SECRET_TG_CHAT_ID   "YOUR_TELEGRAM_CHAT_ID"

// WhatsApp Cloud API (test sender)
// Set CONFIG_WHATSAPP_ENABLED to 1 after filling these values locally.
#define CONFIG_WA_GRAPH_API_VERSION "v27.0"
#define SECRET_WA_ACCESS_TOKEN      "YOUR_META_ACCESS_TOKEN"
#define SECRET_WA_PHONE_NUMBER_ID   "YOUR_META_PHONE_NUMBER_ID"
#define SECRET_WA_RECIPIENT_PHONE   "YOUR_WHATSAPP_NUMBER_WITH_COUNTRY_CODE"

// Wi-Fi
#define CONFIG_WIFI_SSID     "YOUR_WIFI_SSID"
#define CONFIG_WIFI_PASSWORD "YOUR_WIFI_PASSWORD"

// Discord webhook (the URL is a secret)
#define SECRET_DISCORD_WEBHOOK_URL "YOUR_DISCORD_WEBHOOK_URL"

// Gmail SMTP, port 465, using a Google App Password
#define CONFIG_GMAIL_SMTP_HOST "smtp.gmail.com"
#define CONFIG_GMAIL_SMTP_PORT 465
#define SECRET_GMAIL_USER     "YOUR_GMAIL_ADDRESS"
#define SECRET_GMAIL_APP_PASS "YOUR_GMAIL_APP_PASSWORD"
#define SECRET_GMAIL_TO       "RECIPIENT_GMAIL_ADDRESS"
