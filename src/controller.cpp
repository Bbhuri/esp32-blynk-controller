#include "controller.h"

#include <Arduino.h>

#include "config.h"
#include "relays.h"
#include "sensors.h"
#include "settings.h"

namespace controller {

namespace {

uint32_t lastPollMs_ = 0;
bool hasPolled_ = false;

// พัดลม: เปิดเมื่อ T > fanOnTempC, ปิดเมื่อ T < fanOffTempC, ระหว่างนั้นคงเดิม (กันรีเลย์สั่น)
// ปั๊ม:  เปิดเมื่อ H < pumpOnHumidityPct, ปิดเมื่อ H > pumpOffHumidityPct, ระหว่างนั้นคงเดิม
void decide() {
  if (sensors::isDataStale()) {
    // โหมดปลอดภัย (ผู้ใช้เลือก): ไม่มีข้อมูลเซนเซอร์ -> ปิดทั้งหมด
    relays::allOff();
    return;
  }

  const Settings& s = settings::current();
  float tempC = sensors::temperatureC();
  float humidityPct = sensors::humidityPct();

  if (tempC > s.fanOnTempC) relays::setFan(true);
  else if (tempC < s.fanOffTempC) relays::setFan(false);

  if (humidityPct < s.pumpOnHumidityPct) relays::setPump(true);
  else if (humidityPct > s.pumpOffHumidityPct) relays::setPump(false);
}

}  // namespace

void update() {
  uint32_t now = millis();
  if (hasPolled_ && now - lastPollMs_ < config::kSensorPollIntervalMs) return;
  hasPolled_ = true;
  lastPollMs_ = now;

  sensors::poll();
  decide();

  Serial.printf("T=%.1f H=%.1f fan=%d pump=%d sensors=%d/%d\n", sensors::temperatureC(), sensors::humidityPct(),
                relays::fanIsOn(), relays::pumpIsOn(), sensors::okCount(), sensors::polledCount());
}

}  // namespace controller
