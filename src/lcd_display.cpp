#include "lcd_display.h"

#include <LiquidCrystal_I2C.h>
#include <Wire.h>

#include "config.h"

namespace lcd_display {

namespace {

LiquidCrystal_I2C* lcd_ = nullptr;

uint8_t findAddress() {
  const uint8_t candidates[] = {0x27, 0x3F};
  for (uint8_t address : candidates) {
    Wire.beginTransmission(address);
    if (Wire.endTransmission() == 0) return address;
  }
  return 0;
}

}  // namespace

void begin() {
  Wire.begin(config::kI2cSdaPin, config::kI2cSclPin);
  uint8_t address = findAddress();
  if (address == 0) {
    Serial.println("ไม่พบจอ LCD (I2C 0x27/0x3F)");
    return;
  }
  lcd_ = new LiquidCrystal_I2C(address, config::kLcdColumns, config::kLcdRows);
  lcd_->init();
  lcd_->backlight();
}

bool isAvailable() { return lcd_ != nullptr; }

void clear() {
  if (lcd_) lcd_->clear();
}

void printLine(uint8_t row, const char* text) {
  if (!lcd_) return;
  char buffer[config::kLcdColumns + 1];
  snprintf(buffer, sizeof(buffer), "%-20.20s", text);
  lcd_->setCursor(0, row);
  lcd_->print(buffer);
}

}  // namespace lcd_display
