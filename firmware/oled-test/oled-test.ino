#include <Arduino.h>
#include <Wire.h>
#include <U8g2lib.h>

// Temporary OLED smoke test. Uses SSD1306 128x32 I2C, SDA=21, SCL=22.
// This sketch replaces the running firmware until the main firmware is flashed again.
U8G2_SSD1306_128X32_UNIVISION_F_HW_I2C oled(U8G2_R0, U8X8_PIN_NONE);
uint8_t address = 0;
uint32_t lastDraw = 0;

void setup() {
  Serial.begin(115200);
  Wire.begin(21, 22);
  Wire.setClock(100000);
  Serial.println("Smart Study Desk OLED test: scanning I2C");
  for (uint8_t candidate = 0x08; candidate < 0x78; ++candidate) {
    Wire.beginTransmission(candidate);
    if (Wire.endTransmission() == 0) {
      Serial.printf("I2C device at 0x%02X\n", candidate);
      if (candidate == 0x3C || candidate == 0x3D) address = candidate;
    }
  }
  if (!address) {
    Serial.println("No OLED at 0x3C or 0x3D. Check power, wiring, and display model.");
    return;
  }
  oled.setI2CAddress(address << 1);
  oled.begin();
  Serial.printf("OLED initialized at 0x%02X with 128x32 layout\n", address);
}

void loop() {
  if (!address || millis() - lastDraw < 1000) return;
  lastDraw = millis();
  oled.clearBuffer();
  oled.setFont(u8g2_font_6x10_tf);
  oled.drawStr(0, 10, "SMART STUDY DESK");
  oled.drawHLine(0, 14, 128);
  oled.setFont(u8g2_font_9x15B_tf);
  oled.drawStr(0, 30, "OLED ONLINE");
  char line[24];
  snprintf(line, sizeof(line), "Uptime %lu s", (unsigned long)(millis() / 1000));
  oled.drawStr(0, 61, line);
  oled.sendBuffer();
  Serial.println(line);
}
