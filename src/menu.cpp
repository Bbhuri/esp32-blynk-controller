#include "menu.h"

#include <Arduino.h>

#include "buttons.h"
#include "config.h"
#include "lcd_display.h"
#include "relays.h"
#include "sensors.h"
#include "controller.h"
#include "settings.h"
#include "wifi_service.h"

namespace menu {

namespace {

enum class Screen { Main, Live, Edit };

constexpr uint8_t kEditFieldCount = 4;

Screen screen_ = Screen::Main;
uint8_t editField_ = 0;         // 0..3
Settings editDraft_;            // สำเนาที่กำลังแก้ (ยังไม่บันทึก)
uint32_t lastActivityMs_ = 0;
uint32_t lastDrawMs_ = 0;
uint32_t invalidMessageUntilMs_ = 0;
uint32_t setupApNoticeUntilMs_ = 0;
bool addDeviceHandled_ = false;

float* editFieldValue(uint8_t field) {
  switch (field) {
    case 0: return &editDraft_.fanOffTempC;
    case 1: return &editDraft_.fanOnTempC;
    case 2: return &editDraft_.pumpOnHumidityPct;
    default: return &editDraft_.pumpOffHumidityPct;
  }
}

void showScreen(Screen next) {
  screen_ = next;
  lcd_display::clear();
  lastDrawMs_ = 0;  // บังคับวาดใหม่ทันที
}

void drawSetupApNotice() {
  char line[40];
  lcd_display::printLine(0, "WiFi setup mode");
  snprintf(line, sizeof(line), "SSID:%s", config::kSetupApSsid);
  lcd_display::printLine(1, line);
  snprintf(line, sizeof(line), "Pass:%s", config::kSetupApPassword);
  lcd_display::printLine(2, line);
  snprintf(line, sizeof(line), "%s/wifi", config::kSetupApAddress);
  lcd_display::printLine(3, line);
}

void drawMain() {
  const Settings& s = settings::current();
  char line[40];
  snprintf(line, sizeof(line), "Set T: %.1f-%.1f \xDF" "C", s.fanOffTempC, s.fanOnTempC);
  lcd_display::printLine(0, line);
  snprintf(line, sizeof(line), "Set H: %.1f-%.1f %%", s.pumpOnHumidityPct, s.pumpOffHumidityPct);
  lcd_display::printLine(1, line);
  lcd_display::printLine(2, relays::pumpIsOn() ? "Pump Status: On" : "Pump Status: Off");
  lcd_display::printLine(3, relays::fanIsOn() ? "Fan Status : On" : "Fan Status : Off");
}

void drawLive() {
  char line[40];
  if (isnan(sensors::temperatureC())) {
    snprintf(line, sizeof(line), "T: --   H: --");
  } else {
    snprintf(line, sizeof(line), "T:%.1f\xDF" "C  H:%.1f%%", sensors::temperatureC(), sensors::humidityPct());
  }
  lcd_display::printLine(0, line);
  snprintf(line, sizeof(line), "Sensors OK: %d/%d", sensors::okCount(), sensors::polledCount());
  lcd_display::printLine(1, line);
  snprintf(line, sizeof(line), "Fan:%s Pump:%s", relays::fanIsOn() ? "On" : "Off", relays::pumpIsOn() ? "On" : "Off");
  lcd_display::printLine(2, line);

  if (wifi_service::isConnected()) lcd_display::printLine(3, wifi_service::localIpString().c_str());
  else if (wifi_service::isSetupApActive()) lcd_display::printLine(3, config::kSetupApAddress);
  else lcd_display::printLine(3, "WiFi: connecting...");
}

void drawEdit() {
  static const char* const kFieldNames[kEditFieldCount] = {"FanOff T <", "FanOn  T >", "PumpOn H <", "PumpOff H>"};
  if (millis() < invalidMessageUntilMs_) {
    lcd_display::printLine(0, "Invalid range!");
    lcd_display::printLine(1, "Off must be < On");
    lcd_display::printLine(2, "");
    lcd_display::printLine(3, "");
    return;
  }
  char line[40];
  for (uint8_t i = 0; i < kEditFieldCount; i++) {
    snprintf(line, sizeof(line), "%c%-10s %6.1f", i == editField_ ? '>' : ' ', kFieldNames[i], *editFieldValue(i));
    lcd_display::printLine(i, line);
  }
}

void draw() {
  if (millis() < setupApNoticeUntilMs_) {
    drawSetupApNotice();
    return;
  }
  switch (screen_) {
    case Screen::Main: drawMain(); break;
    case Screen::Live: drawLive(); break;
    case Screen::Edit: drawEdit(); break;
  }
}

// Add Device (GPIO32) กดค้าง 3 วินาที -> เปิด Wi-Fi ตั้งค่า (ไม่ลบ Wi-Fi เดิม ไม่รีสตาร์ท)
void handleAddDevice(uint32_t now) {
  Button& button = buttons::addDeviceButton;
  if (!button.isHeld()) addDeviceHandled_ = false;
  if (button.isHeld() && !addDeviceHandled_ && button.heldMs() > config::kAddDeviceHoldMs) {
    addDeviceHandled_ = true;
    wifi_service::startSetupAp();
    setupApNoticeUntilMs_ = now + config::kSetupApNoticeMs;
    showScreen(screen_);
  }
  button.takePress();  // ทิ้งเหตุการณ์กดสั้น
}

// คืน true ถ้ามีการกดปุ่ม (ใช้รีเซ็ตตัวจับเวลา idle)
bool handleBrowse() {
  bool acted = false;
  if (buttons::upButton.takePress() || buttons::downButton.takePress()) {
    showScreen(screen_ == Screen::Main ? Screen::Live : Screen::Main);
    acted = true;
  }
  if (buttons::setButton.takePress()) {
    editDraft_ = settings::current();
    editField_ = 0;
    invalidMessageUntilMs_ = 0;
    showScreen(Screen::Edit);
    acted = true;
  }
  buttons::exitButton.takePress();
  return acted;
}

bool handleEdit(uint32_t now) {
  bool acted = false;
  if (buttons::upButton.takeRepeat()) {
    *editFieldValue(editField_) += config::kEditStep;
    acted = true;
  }
  if (buttons::downButton.takeRepeat()) {
    *editFieldValue(editField_) -= config::kEditStep;
    acted = true;
  }
  if (buttons::setButton.takePress()) {  // ไปช่องถัดไป ช่องสุดท้าย = บันทึก
    acted = true;
    if (editField_ < kEditFieldCount - 1) {
      editField_++;
    } else if (controller::applyThresholds(editDraft_)) {
      showScreen(Screen::Main);
    } else {
      invalidMessageUntilMs_ = now + config::kUiMessageMs;
    }
  }
  if (buttons::exitButton.takePress()) {  // ยกเลิก ไม่บันทึก
    showScreen(Screen::Main);
    acted = true;
  }
  if (now - lastActivityMs_ > config::kUiIdleTimeoutMs) showScreen(Screen::Main);
  return acted;
}

}  // namespace

void begin() {
  lastActivityMs_ = millis();
  showScreen(Screen::Main);
}

void update() {
  buttons::update();
  uint32_t now = millis();

  handleAddDevice(now);
  bool acted = (screen_ == Screen::Edit) ? handleEdit(now) : handleBrowse();

  if (acted) {
    lastActivityMs_ = now;
    lastDrawMs_ = 0;
  }
  if (now - lastDrawMs_ > config::kLcdRefreshMs) {
    lastDrawMs_ = now;
    draw();
  }
}

}  // namespace menu
