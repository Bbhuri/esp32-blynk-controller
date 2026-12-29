#include "menu.h"

#include <Arduino.h>

#include "buttons.h"
#include "config.h"
#include "controller.h"
#include "lcd_display.h"
#include "mqtt_link.h"
#include "panel.h"
#include "sensors.h"
#include "time_sync.h"
#include "wifi_service.h"

namespace menu {

namespace {

// ต่อเมนู (gl::Panel ใน lib/gl_core) เข้ากับของจริงบนบอร์ด
class BoardHost : public gl::PanelHost {
 public:
  void view(gl::PanelView& v) override {
    controller::fillPanelView(v);
    v.tempC = sensors::temperatureC();
    v.humidityPct = sensors::humidityPct();
    v.haveReading = !isnan(v.tempC) && !isnan(v.humidityPct);
    for (uint8_t address = 1; address <= config::kMaxSensorAddress; address++) {
      if (!sensors::isPolled(address)) continue;
      const SensorReading& r = sensors::reading(address);
      v.sensors[v.sensorCount++] = {address, r.ok, r.tempC, r.humidityPct};
    }

    v.minuteOfDay = -1;
    int64_t epoch = time_sync::epochSec();
    if (epoch > 0) {
      time_t local = (time_t)(epoch + time_sync::kTzOffsetMin * 60);
      struct tm parts;
      gmtime_r(&local, &parts);
      v.minuteOfDay = parts.tm_hour * 60 + parts.tm_min;
      v.day = parts.tm_mday;
      v.month = parts.tm_mon + 1;
    }

    if (wifi_service::isConnected()) snprintf(v.network, sizeof(v.network), "IP %s", wifi_service::localIpString().c_str());
    else snprintf(v.network, sizeof(v.network), wifi_service::isSetupApActive() ? "WiFi: setup mode" : "WiFi: connecting...");
    const char* link = !mqtt_link::isConfigured() ? "not set" : controller::serverOnline() ? "online" : mqtt_link::isConnected() ? "broker" : "offline";
    snprintf(v.server, sizeof(v.server), "%s", link);
    snprintf(v.mode, sizeof(v.mode), "%s", controller::modeText());
  }

  const gl::Config& config() override { return controller::currentConfig(); }
  bool applyConfig(const gl::Config& c) override { return controller::applyConfig(c); }
  gl::ManualResult manual(gl::Actuator who, gl::ManualAction action) override {
    return controller::manualCommand(who, action);
  }
  void openWifiSetup() override { wifi_service::requestSetupAp(); }

  const char* wifiSetupLine(int row) override {
    static char password[24], address[24];
    switch (row) {
      case 0: return "Join this WiFi:";
      case 1: return config::kSetupApSsid;
      case 2: snprintf(password, sizeof(password), "Pass: %s", config::kSetupApPassword); return password;
      default: snprintf(address, sizeof(address), "%s/wifi", config::kSetupApAddress); return address;
    }
  }
};

BoardHost host_;
gl::Panel panel_(&host_);
uint32_t lastDrawMs_ = 0;
bool exitHoldHandled_ = false;

void draw(uint32_t now) {
  char lines[gl::kPanelRows][gl::kPanelColumns + 1];
  panel_.render(now, lines);
  for (int row = 0; row < gl::kPanelRows; row++) lcd_display::printLine(row, lines[row]);
}

// Exit กดค้าง 3 วินาที (หน้าไหนก็ได้) -> เปิด/ยกเลิกหยุดฉุกเฉิน
bool handleExitHold(uint32_t now) {
  Button& button = buttons::exitButton;
  if (!button.isHeld()) exitHoldHandled_ = false;
  if (!button.isHeld() || exitHoldHandled_ || button.heldMs() <= config::kEstopHoldMs) return false;
  exitHoldHandled_ = true;
  bool on = !controller::estopActive();
  controller::setEstop(on);
  panel_.estopChanged(on, now);
  return true;
}

// ส่งปุ่มที่ถูกกดให้เมนู คืน true ถ้ามีการกด
bool handleKeys(uint32_t now) {
  struct { Button& button; gl::Key key; } const keys[] = {
      {buttons::fanPumpButton, gl::Key::FanPump}, {buttons::okButton, gl::Key::Ok},   {buttons::upButton, gl::Key::Up},
      {buttons::downButton, gl::Key::Down}, {buttons::exitButton, gl::Key::Exit},
  };
  bool acted = false;
  for (const auto& k : keys) {
    bool arrow = k.key == gl::Key::Up || k.key == gl::Key::Down;
    // กดค้างแล้ววิ่งต่อเฉพาะตอนปรับตัวเลข ไม่ให้เคอร์เซอร์ในรายการวิ่งเลย
    if (arrow && panel_.adjusting() ? k.button.takeRepeat() : k.button.takePress()) {
      panel_.press(k.key, now);
      acted = true;
    }
  }
  return acted;
}

}  // namespace

void begin() { draw(millis()); }

void update() {
  buttons::update();
  uint32_t now = millis();
  bool changed = handleExitHold(now);
  changed |= handleKeys(now);
  panel_.update(now);
  if (changed || now - lastDrawMs_ > config::kLcdRefreshMs) {
    lastDrawMs_ = now;
    draw(now);
  }
}

}  // namespace menu
