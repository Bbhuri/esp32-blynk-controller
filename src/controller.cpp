#include "controller.h"

#include <Arduino.h>
#include <esp_timer.h>

#include "cabinet.h"
#include "config.h"
#include "relays.h"
#include "sensors.h"
#include "settings.h"
#include "time_sync.h"

namespace controller {

namespace {

// ยังไม่มี MQTT (ขั้นถัดไป): ข้อความขาออกถูกทิ้ง ตัวตู้ควบคุมเองได้ครบตามกฎ
class OfflineTransport : public gl::Transport {
 public:
  bool connected() override { return false; }
  void publish(const char*, const std::string&, bool) override {}
};

OfflineTransport transport_;
gl::Cabinet* cabinet_ = nullptr;
uint32_t lastPollMs_ = 0;
bool hasPolled_ = false;
bool savedEstop_ = false;
bool savedResting_ = false;

// มิลลิวินาทีตั้งแต่เปิดเครื่องแบบ 64 บิต (millis() ล้นทุก 49 วัน ใช้กับตัวจับเวลาปั๊มไม่ได้)
uint64_t nowMs() { return (uint64_t)(esp_timer_get_time() / 1000); }

void applyOutputs() {
  relays::setFan(cabinet_->control().fan());
  relays::setPump(cabinet_->control().pump());
}

// ค่าตั้งที่เปลี่ยน (จากหน้าตู้หรือเซิร์ฟเวอร์) และสถานะที่ต้องรอดหลังไฟดับ เขียนแฟลชเฉพาะเมื่อเปลี่ยน
void persistChanges(uint64_t now) {
  settings::save(cabinet_->control().config());
  bool estop = cabinet_->control().estop();
  if (estop != savedEstop_) {
    settings::saveEstop(estop);
    savedEstop_ = estop;
  }
  bool resting = cabinet_->control().resting(now);
  if (resting != savedResting_) {
    settings::saveResting(resting);
    savedResting_ = resting;
  }
}

}  // namespace

void begin() {
  settings::load();
  gl::Timing timing;
  timing.telemetryMs = 60000;
  timing.outboxMax = 120;
  cabinet_ = new gl::Cabinet(&transport_, timing);
  cabinet_->control().setConfig(settings::config());

  settings::Runtime saved = settings::loadRuntime();
  if (saved.estop) cabinet_->control().setEstop(true);          // หยุดฉุกเฉินต้องยังอยู่หลังไฟกลับ
  if (saved.resting) cabinet_->control().restoreRest(nowMs());  // พักปั๊มเต็มเวลาอีกรอบ
  savedEstop_ = saved.estop;
  savedResting_ = saved.resting;
}

void update() {
  uint32_t now = millis();
  if (hasPolled_ && now - lastPollMs_ < config::kSensorPollIntervalMs) return;
  hasPolled_ = true;
  lastPollMs_ = now;

  sensors::poll();
  gl::SensorSample samples[config::kMaxSensorAddress];
  int count = 0;
  for (uint8_t address = 1; address <= config::kMaxSensorAddress; address++) {
    if (!sensors::isPolled(address)) continue;
    const SensorReading& r = sensors::reading(address);
    samples[count++] = {address, r.ok, r.tempC, r.humidityPct};
  }

  uint64_t t = nowMs();
  cabinet_->tick(t, time_sync::epochSec(), time_sync::kTzOffsetMin, samples, count);
  applyOutputs();
  persistChanges(t);

  Serial.printf("T=%.1f H=%.1f fan=%d pump=%d sensors=%d/%d mode=%s time=%s\n", sensors::temperatureC(),
                sensors::humidityPct(), relays::fanIsOn(), relays::pumpIsOn(), sensors::okCount(),
                sensors::polledCount(), cabinet_->control().mode(t), time_sync::isSynced() ? "ok" : "no");
}

bool applyThresholds(const Settings& candidate) {
  if (!settings::isValid(candidate)) return false;
  gl::Config c = settings::withThresholds(cabinet_->control().config(), candidate);
  if (!cabinet_->setLocalConfig(c, time_sync::epochSec())) return false;
  persistChanges(nowMs());
  return true;
}

void setEstop(bool on) {
  cabinet_->control().setEstop(on);
  // ตัดสินใจและสั่งรีเลย์ทันที ไม่รอรอบอ่านเซนเซอร์ถัดไป
  hasPolled_ = false;
  update();
}

bool estopActive() { return cabinet_->control().estop(); }

}  // namespace controller
