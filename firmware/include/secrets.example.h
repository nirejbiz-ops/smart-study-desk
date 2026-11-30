#pragma once
#define WIFI_SSID "YOUR_WIFI_NAME"
#define WIFI_PASSWORD "YOUR_WIFI_PASSWORD"
#define DESK_API_URL "https://desk.jerindev.in/api/device/sync"
#define DEVICE_TOKEN "PASTE_UNIQUE_DEVICE_TOKEN"
// Three-pin active buzzer module: S -> GPIO4, VCC -> 3V3, GND -> GND.
#define BUZZER_PIN 4
#define BUZZER_ACTIVE 1
// For ESP32 Arduino core 2.x only. Core 3.x uses its built-in CA bundle.
#define ROOT_CA_PEM "-----BEGIN CERTIFICATE-----\nPASTE_CA_CERTIFICATE\n-----END CERTIFICATE-----\n"
