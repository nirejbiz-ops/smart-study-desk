#include <Arduino.h>
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <U8g2lib.h>
#include <WebServer.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <Wire.h>
#include <esp_arduino_version.h>
#include <esp_timer.h>
#include <time.h>
#include <atomic>
#include "secrets.h"

// OLED wiring confirmed on the physical desk: address 0x3C, SDA 21, SCL 22.
U8G2_SSD1306_128X32_UNIVISION_F_HW_I2C display(U8G2_R0, U8X8_PIN_NONE);
WiFiClientSecure tls;
Preferences wifiPrefs;
WebServer setupWeb(80);
String setupSsid, setupPassword;
std::atomic<bool> setupMode{false};

struct DeskTimer {
  String phase = "focus";
  String status = "idle";
  int64_t endAt = 0;
  int64_t remainingMs = 1500000;
  int64_t focusMs = 1500000;
  int64_t breakMs = 300000;
  int version = 0;
  bool received = false;
} timerState;

struct Alert {
  uint8_t pulsesLeft = 0;
  bool sounding = false;
  uint64_t nextAt = 0;
  uint16_t pulseMs = 130;
} alert;

struct SyncResult {
  bool ok = false;
  int httpCode = 0;
  int version = -1;
  int64_t receivedAt = 0;
  int64_t serverTime = 0;
  int64_t endAt = 0;
  int64_t remainingMs = 0;
  int64_t focusMs = 0;
  int64_t breakMs = 0;
  char phase[8] = {};
  char status[8] = {};
};
QueueHandle_t syncQueue = nullptr;
std::atomic<int> reportedVersion{0};
int64_t serverOffsetMs = 0;
uint64_t lastDrawMs = 0;
uint64_t lastCadenceLogMs = 0;
uint32_t maxDrawGapMs = 0;
uint64_t wifiLossStartedMs = 0;
int64_t lastAlertBoundary = -1;
bool connected = false;
constexpr int SENSOR_TRIG_PIN = 5;
constexpr int SENSOR_ECHO_PIN = 18; // HC-SR04 echo must pass through a 5V-to-3.3V divider.
constexpr uint16_t NEAR_CM = 80;
portMUX_TYPE echoMux = portMUX_INITIALIZER_UNLOCKED;
volatile uint32_t echoRiseUs = 0, echoPulseUs = 0, echoSequence = 0;
uint32_t lastEchoSequence = 0;
uint64_t lastSensorPingMs = 0, lastNearMs = 0, lastDistanceLogMs = 0, pausedSinceMs = 0;
constexpr uint64_t PAUSED_QR_MS = 300000; // 5 minutes
uint8_t nearHits = 0;
bool personNearby = false;

// Version 2 / low-error-correction QR for https://desk.jerindev.in.
// One module per OLED pixel; a 3-pixel quiet margin fits the 32-pixel height.
const uint32_t deskQr[25] PROGMEM = {
  0x01FDC17F, 0x01051941, 0x0175935D, 0x0175775D, 0x0175F65D,
  0x01042741, 0x01FD557F, 0x00010C00, 0x01E91473, 0x00B1E1BB,
  0x0060C6E6, 0x00C8D239, 0x01EE085D, 0x0093B63B, 0x007BFBD0,
  0x00DD0F1C, 0x007FD67F, 0x00114700, 0x0015627F, 0x00F11741,
  0x007F1B5D, 0x01CF525D, 0x00A60C5D, 0x00FED741, 0x01C21F7F
};

uint64_t localMs() { return (uint64_t)(esp_timer_get_time() / 1000); }
int64_t serverNow() { return (int64_t)localMs() + serverOffsetMs; }

void IRAM_ATTR onEchoChange() {
  const uint32_t at = micros();
  const bool high = digitalRead(SENSOR_ECHO_PIN);
  portENTER_CRITICAL_ISR(&echoMux);
  if (high) echoRiseUs = at;
  else if (echoRiseUs) {
    const uint32_t width = at - echoRiseUs;
    if (width >= 100 && width <= 25000) {
      echoPulseUs = width;
      ++echoSequence;
    }
    echoRiseUs = 0;
  }
  portEXIT_CRITICAL_ISR(&echoMux);
}

void tickPresence() {
  const uint64_t now = localMs();
  if (now - lastSensorPingMs < 250) return;
  lastSensorPingMs = now;
  uint32_t sequence, pulse;
  portENTER_CRITICAL(&echoMux);
  sequence = echoSequence;
  pulse = echoPulseUs;
  portEXIT_CRITICAL(&echoMux);
  if (sequence != lastEchoSequence) {
    lastEchoSequence = sequence;
    const uint32_t cm = pulse / 58;
    if (now - lastDistanceLogMs >= 500) {
      lastDistanceLogMs = now;
      Serial.printf("ULTRASONIC: %lu cm\n", (unsigned long)cm);
    }
    if (cm >= 5 && cm <= NEAR_CM) {
      if (nearHits < 3) ++nearHits;
      lastNearMs = now;
      if (nearHits >= 2 && !personNearby) {
        personNearby = true;
        Serial.printf("PRESENCE: near %lu cm\n", (unsigned long)cm);
      }
    } else nearHits = 0;
  } else if (now - lastDistanceLogMs >= 1000) {
    lastDistanceLogMs = now;
    Serial.println("ULTRASONIC: no echo");
  }
  if (personNearby && now - lastNearMs > 5000) {
    personNearby = false;
    nearHits = 0;
    Serial.println("PRESENCE: away");
  }
  digitalWrite(SENSOR_TRIG_PIN, LOW);
  delayMicroseconds(2);
  digitalWrite(SENSOR_TRIG_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(SENSOR_TRIG_PIN, LOW);
}

void drawWebsiteQr() {
  display.setFont(u8g2_font_6x10_tf);
  display.drawStr(0, 9, "WELCOME BACK");
  display.drawStr(0, 20, "SCAN FOR DESK");
  display.drawStr(0, 30, "desk.jerindev.in");
  display.drawBox(96, 0, 32, 32);
  display.setDrawColor(0);
  for (int y = 0; y < 25; ++y) {
    const uint32_t row = pgm_read_dword(&deskQr[y]);
    for (int x = 0; x < 25; ++x) {
      if (row & (1UL << x)) display.drawPixel(99 + x, 3 + y);
    }
  }
  display.setDrawColor(1);
}

void driveBuzzer(bool on) {
  if (BUZZER_PIN < 0) return;
  if (BUZZER_ACTIVE) digitalWrite(BUZZER_PIN, on ? HIGH : LOW);
  else if (on) tone(BUZZER_PIN, 2200);
  else noTone(BUZZER_PIN);
}

void showOutputTest(const char *label) {
  display.clearBuffer();
  display.setFont(u8g2_font_6x12_tf);
  display.drawStr(0, 11, "OUTPUT TEST");
  display.drawStr(0, 28, label);
  display.sendBuffer();
  Serial.printf("OUTPUT TEST: %s\n", label);
}

void runOutputTest() {
  showOutputTest("BUZZER / GPIO4");
  for (int i = 0; i < 3; ++i) {
    driveBuzzer(true);
    delay(180);
    driveBuzzer(false);
    delay(160);
  }
}

void queueBreakAlert(bool breakStarting, int64_t boundary) {
  if (boundary <= lastAlertBoundary) return;
  lastAlertBoundary = boundary;
  alert.pulsesLeft = breakStarting ? 2 : 3;
  alert.pulseMs = breakStarting ? 160 : 110;
  alert.sounding = false;
  alert.nextAt = localMs();
  Serial.println(breakStarting ? "ALERT: break started" : "ALERT: break ended");
}

void tickAlert() {
  if (!alert.pulsesLeft || localMs() < alert.nextAt) return;
  if (alert.sounding) {
    driveBuzzer(false);
    alert.sounding = false;
    --alert.pulsesLeft;
    alert.nextAt = localMs() + 110;
  } else {
    driveBuzzer(true);
    alert.sounding = true;
    alert.nextAt = localMs() + alert.pulseMs;
  }
}

// Predict phase completion from the last server deadline. The version remains
// server-owned; a later sync reconciles the local prediction.
void advanceLocalTimer() {
  if (!timerState.received || timerState.status != "running") return;
  int64_t now = serverNow();
  for (int i = 0; i < 8 && timerState.endAt > 0 && timerState.endAt <= now; ++i) {
    int64_t boundary = timerState.endAt;
    bool breakStarting = timerState.phase == "focus";
    timerState.phase = breakStarting ? "break" : "focus";
    timerState.endAt += breakStarting ? timerState.breakMs : timerState.focusMs;
    timerState.remainingMs = breakStarting ? timerState.breakMs : timerState.focusMs;
    if (now - boundary < 10000) queueBreakAlert(breakStarting, boundary);
  }
}

void drawDesk() {
  display.clearBuffer();
  if (setupMode) {
    display.setFont(u8g2_font_6x10_tf);
    display.drawStr(0, 10, "WI-FI SETUP");
    display.drawStr(0, 20, (String("AP: ") + setupSsid).c_str());
    display.drawStr(0, 30, (String("PW: ") + setupPassword).c_str());
    display.sendBuffer();
    return;
  }
  const bool idle = timerState.received && timerState.status == "idle";
  const bool pausedLong = timerState.received && timerState.status == "paused" &&
                          pausedSinceMs > 0 && (localMs() - pausedSinceMs >= PAUSED_QR_MS);
  if (personNearby || idle || pausedLong) {
    drawWebsiteQr();
    display.sendBuffer();
    return;
  }
  display.setFont(u8g2_font_6x12_tf);
  display.drawStr(0, 10, timerState.phase == "focus" ? "FOCUS" : "BREAK");
  display.drawStr(82, 10, connected ? "ONLINE" : "OFFLINE");
  int64_t left = timerState.status == "running"
    ? max((int64_t)0, timerState.endAt - serverNow()) : timerState.remainingMs;
  uint32_t seconds = (uint32_t)((left + 999) / 1000);
  char clockText[12];
  snprintf(clockText, sizeof(clockText), "%02lu:%02lu",
           (unsigned long)(seconds / 60), (unsigned long)(seconds % 60));
  display.setFont(u8g2_font_logisoso20_tf);
  display.drawStr(0, 31, clockText);
  display.sendBuffer();
}

void startSetupPortal() {
  if (setupMode) return;
  setupMode = true;
  connected = false;
  char suffix[5], password[11];
  snprintf(suffix, sizeof(suffix), "%04X", (unsigned)(ESP.getEfuseMac() & 0xFFFF));
  snprintf(password, sizeof(password), "D%08lu", (unsigned long)(esp_random() % 100000000UL));
  setupSsid = String("Desk-") + suffix;
  setupPassword = password;
  WiFi.mode(WIFI_AP);
  WiFi.softAP(setupSsid.c_str(), setupPassword.c_str());
  setupWeb.on("/", HTTP_GET, []() {
    setupWeb.send(200, "text/html", R"HTML(<!doctype html><html><meta name="viewport" content="width=device-width,initial-scale=1"><title>Study Desk Wi-Fi</title><body style="font:16px system-ui;max-width:28rem;margin:3rem auto;padding:1rem"><h1>Connect Study Desk</h1><p>Enter a 2.4 GHz Wi-Fi network. The desk saves these details on the device.</p><form method="post" action="/save"><label>Network name<br><input name="ssid" required maxlength="32" style="width:100%;padding:.6rem"></label><p><label>Wi-Fi password<br><input name="password" type="password" minlength="8" maxlength="63" required style="width:100%;padding:.6rem"></label></p><button style="padding:.7rem 1.2rem">Save and connect</button></form></body></html>)HTML");
  });
  setupWeb.on("/save", HTTP_POST, []() {
    String ssid = setupWeb.arg("ssid"), password = setupWeb.arg("password");
    if (ssid.length() < 1 || ssid.length() > 32 || password.length() < 8 || password.length() > 63) {
      setupWeb.send(400, "text/plain", "Invalid Wi-Fi details");
      return;
    }
    wifiPrefs.putString("ssid", ssid);
    wifiPrefs.putString("password", password);
    setupWeb.send(200, "text/html", "<h1>Saved</h1><p>The desk is restarting. Rejoin your normal Wi-Fi and open desk.jerindev.in.</p>");
    delay(1000);
    ESP.restart();
  });
  setupWeb.begin();
  Serial.printf("SETUP: connect to %s using %s, then open http://192.168.4.1\n",
                setupSsid.c_str(), setupPassword.c_str());
}

// Network work stays on core 0. The Arduino loop on core 1 owns the timer,
// OLED, and buzzer; it never waits for TLS or the API.
void syncTask(void *) {
  uint64_t lastNtpRequestMs = 0, lastWifiRetryMs = 0;
  for (;;) {
    const uint64_t started = localMs();
    if (setupMode) { vTaskDelay(pdMS_TO_TICKS(2000)); continue; }
    SyncResult result;
    if (WiFi.status() != WL_CONNECTED) {
      if (started - lastWifiRetryMs >= 10000) {
        lastWifiRetryMs = started;
        WiFi.reconnect();
      }
    } else if (time(nullptr) < 1700000000) {
      if (started - lastNtpRequestMs >= 10000 || lastNtpRequestMs == 0) {
        lastNtpRequestMs = started;
        configTime(0, 0, "time.google.com", "pool.ntp.org");
        Serial.println("Waiting for network time before HTTPS");
      }
    } else {
      HTTPClient http;
      http.setTimeout(3000);
      if (http.begin(tls, DESK_API_URL)) {
        http.addHeader("Content-Type", "application/json");
        http.addHeader("Authorization", String("Bearer ") + DEVICE_TOKEN);
        JsonDocument body;
        body["deviceId"] = "desk-1";
        body["appliedVersion"] = reportedVersion.load();
        String payload;
        serializeJson(body, payload);
        result.httpCode = http.POST(payload);
        if (result.httpCode == 200) {
          const String responseText = http.getString();
          result.receivedAt = (int64_t)localMs();
          JsonDocument response;
          if (!deserializeJson(response, responseText)) {
            JsonObject desired = response["state"];
            result.version = desired["version"] | -1;
            result.serverTime = desired["serverTime"] | 0LL;
            result.endAt = desired["endAt"] | 0LL;
            result.remainingMs = desired["remainingMs"] | 1500000LL;
            result.focusMs = desired["focusMs"] | 1500000LL;
            result.breakMs = desired["breakMs"] | 300000LL;
            snprintf(result.phase, sizeof(result.phase), "%s", (const char *)(desired["phase"] | ""));
            snprintf(result.status, sizeof(result.status), "%s", (const char *)(desired["status"] | ""));
            result.ok = result.version >= 0 && result.serverTime > 0 &&
                        (strcmp(result.phase, "focus") == 0 || strcmp(result.phase, "break") == 0) &&
                        (strcmp(result.status, "running") == 0 || strcmp(result.status, "paused") == 0 || strcmp(result.status, "idle") == 0);
          }
        }
        http.end();
      }
    }
    xQueueOverwrite(syncQueue, &result);
    const int64_t waitMs = 2000 - (int64_t)(localMs() - started);
    vTaskDelay(pdMS_TO_TICKS(waitMs > 0 ? waitMs : 1));
  }
}

void applySyncResult() {
  SyncResult result;
  if (xQueueReceive(syncQueue, &result, 0) != pdTRUE) return;
  if (!result.ok) {
    connected = false;
    if (result.httpCode && result.httpCode != 200) Serial.printf("SYNC HTTP: %d\n", result.httpCode);
    return;
  }
  if (result.version >= timerState.version) {
    serverOffsetMs = result.serverTime - result.receivedAt;
    if (result.version > timerState.version || !timerState.received) {
      String nextPhase = result.phase, nextStatus = result.status;
      if (timerState.received && timerState.status == "running" &&
          nextStatus == "running" && nextPhase != timerState.phase &&
          timerState.endAt > 0 && timerState.endAt <= result.serverTime &&
          result.serverTime - timerState.endAt < 10000) {
        queueBreakAlert(nextPhase == "break", timerState.endAt);
      }
      timerState.phase = nextPhase;
      timerState.status = nextStatus;
      timerState.endAt = result.endAt;
      timerState.remainingMs = result.remainingMs;
      timerState.focusMs = result.focusMs;
      timerState.breakMs = result.breakMs;
      timerState.version = result.version;
      reportedVersion.store(result.version);
      timerState.received = true;
      Serial.printf("SYNC: v%d %s %s\n", result.version,
                    timerState.phase.c_str(), timerState.status.c_str());
    }
  }
  connected = true;
}

void setup() {
  Serial.begin(115200);
  pinMode(SENSOR_TRIG_PIN, OUTPUT);
  digitalWrite(SENSOR_TRIG_PIN, LOW);
  pinMode(SENSOR_ECHO_PIN, INPUT);
  attachInterrupt(digitalPinToInterrupt(SENSOR_ECHO_PIN), onEchoChange, CHANGE);
  Wire.begin(21, 22);
  display.setI2CAddress(0x3C << 1);
  display.begin();
  if (BUZZER_PIN >= 0 && BUZZER_ACTIVE) { pinMode(BUZZER_PIN, OUTPUT); driveBuzzer(false); }
  runOutputTest();
  wifiPrefs.begin("desk-wifi", false);
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  tls.useBuiltinCACertBundle();
#else
  tls.setCACert(ROOT_CA_PEM);
#endif
  String ssid = wifiPrefs.getString("ssid", WIFI_SSID);
  String password = wifiPrefs.getString("password", WIFI_PASSWORD);
  if (ssid == "SET_2_4_GHZ_SSID" || ssid == "YOUR_WIFI_NAME") startSetupPortal();
  else {
    WiFi.mode(WIFI_STA);
    WiFi.begin(ssid.c_str(), password.c_str());
    wifiLossStartedMs = localMs();
    syncQueue = xQueueCreate(1, sizeof(SyncResult));
    if (!syncQueue || xTaskCreatePinnedToCore(syncTask, "desk-sync", 16384, nullptr, 1, nullptr, 0) != pdPASS) {
      Serial.println("Failed to start network sync task");
    }
  }
  drawDesk();
}

void loop() {
  uint64_t now = localMs();
  if (setupMode) {
    setupWeb.handleClient();
    if (now - lastDrawMs >= 250) { lastDrawMs = now; drawDesk(); }
    return;
  }
  if (WiFi.status() == WL_CONNECTED) wifiLossStartedMs = 0;
  else {
    if (!wifiLossStartedMs) wifiLossStartedMs = now;
    if (now - wifiLossStartedMs > 45000) {
      startSetupPortal();
      return;
    }
  }
  advanceLocalTimer();
  tickAlert();
  tickPresence();
  if (syncQueue) applySyncResult();
  if (timerState.received && timerState.status == "paused") {
    if (!pausedSinceMs) pausedSinceMs = now;
  } else {
    pausedSinceMs = 0;
  }
  if (now - lastDrawMs >= 250) {
    if (lastDrawMs) maxDrawGapMs = max(maxDrawGapMs, (uint32_t)(now - lastDrawMs));
    lastDrawMs = now;
    drawDesk();
  }
  if (now - lastCadenceLogMs >= 10000) {
    lastCadenceLogMs = now;
    Serial.printf("DISPLAY: max redraw gap %lu ms\n", (unsigned long)maxDrawGapMs);
    maxDrawGapMs = 0;
  }
}
