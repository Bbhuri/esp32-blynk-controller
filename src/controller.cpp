#include "controller.h"

#include <Arduino.h>
#include <esp_timer.h>

#include "cabinet.h"
#include "mqtt_link.h"
#include "config.h"
#include "relays.h"
#include "sensors.h"
#include "settings.h"
#include "time_sync.h"

namespace controller {

namespace {

gl::Cabinet* cabinet_ = nullptr;
uint32_t lastPollMs_ = 0;
uint32_t lastRunMs_ = 0;
bool hasPolled_ = false;
bool savedEstop_ = false;
bool savedResting_ = false;
bool savedFanOff_ = false;
bool savedPumpOff_ = false;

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
  bool fanOff = cabinet_->control().heldOff(gl::kFan);
  if (fanOff != savedFanOff_) {
    settings::saveFanOff(fanOff);
    savedFanOff_ = fanOff;
  }
  bool pumpOff = cabinet_->control().heldOff(gl::kPump);
  if (pumpOff != savedPumpOff_) {
    settings::savePumpOff(pumpOff);
    savedPumpOff_ = pumpOff;
  }
}

}  // namespace

void begin() {
  settings::load();
  cabinet_ = new gl::Cabinet(mqtt_link::transport(), 120, settings::config());

  settings::Runtime saved = settings::loadRuntime();
  if (saved.estop) cabinet_->control().setEstop(true);          // หยุดฉุกเฉินต้องยังอยู่หลังไฟกลับ
  if (saved.resting) cabinet_->control().restoreRest(nowMs());  // พักปั๊มเต็มเวลาอีกรอบ
  // ต้องอยู่หลัง setEstop เพราะหยุดฉุกเฉินล้างคำสั่งทั้งหมด
  if (saved.fanOff) cabinet_->control().setManual(gl::kFan, false, 0);
  if (saved.pumpOff) cabinet_->control().setManual(gl::kPump, false, 0);
  savedFanOff_ = saved.fanOff;
  savedPumpOff_ = saved.pumpOff;
  savedEstop_ = saved.estop;
  savedResting_ = saved.resting;
}

// รับข้อความจากเซิร์ฟเวอร์ (คำสั่ง ค่าตั้ง สถานะเซิร์ฟเวอร์) ทุกรอบของลูปหลัก ไม่ต้องรอรอบอ่านเซนเซอร์
void handleMessages() {
  uint64_t t = nowMs();
  int64_t epoch = time_sync::epochSec();
  if (mqtt_link::takeDisconnect()) cabinet_->onMessage("server", "{\"online\":false}", t, epoch, time_sync::kTzOffsetMin);
  std::string topic, payload;
  bool any = false;
  while (mqtt_link::takeMessage(topic, payload)) {
    cabinet_->onMessage(topic, payload, t, epoch, time_sync::kTzOffsetMin);
    any = true;
  }
  if (any) {
    applyOutputs();
    persistChanges(t);
  }
}

void update() {
  handleMessages();
  uint32_t now = millis();
  if (hasPolled_ && now - lastPollMs_ < cabinet_->control().config().checkSeconds * 1000UL) {
    // ระหว่างรอบอ่านเซนเซอร์: ตัดสินตามกฎทุก 1 วินาที (ตัดปั๊ม เวลารดน้ำ คำสั่งหมดอายุ) และส่ง state ตามรอบ
    if (now - lastRunMs_ >= 1000) {
      lastRunMs_ = now;
      uint64_t t = nowMs();
      cabinet_->run(t, time_sync::epochSec(), time_sync::kTzOffsetMin);
      applyOutputs();
      persistChanges(t);
    }
    return;
  }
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

const gl::Config& currentConfig() { return cabinet_->control().config(); }

bool applyConfig(const gl::Config& candidate) {
  if (!cabinet_->setLocalConfig(candidate, time_sync::epochSec())) return false;
  persistChanges(nowMs());
  return true;
}

bool fanHeldOff() { return cabinet_->control().heldOff(gl::kFan); }
bool pumpHeldOff() { return cabinet_->control().heldOff(gl::kPump); }

const char* modeText() {
  const gl::Control& c = cabinet_->control();
  if (c.estop()) return "E-STOP";
  if (c.resting(nowMs())) return "Rest";
  if (c.hasManual(gl::kFan) || c.hasManual(gl::kPump)) return "Manual";
  return "Auto";
}
uint32_t restSeconds() { return cabinet_->control().lockedSeconds(nowMs()); }
bool sensorsLost() { return cabinet_->control().sensorsLost(); }
bool serverOnline() { return cabinet_->serverOnline(); }

gl::ManualResult manualCommand(gl::Actuator who, gl::ManualAction action) {
  uint64_t t = nowMs();
  gl::ManualResult result = cabinet_->manual(who, action, currentConfig().manualMinutes * 60.0, t, time_sync::epochSec(),
                                             time_sync::kTzOffsetMin);
  applyOutputs();
  persistChanges(t);
  return result;
}
bool isManual(gl::Actuator who) { return cabinet_->control().hasManual(who); }
uint32_t fanWaitSeconds() { return cabinet_->control().fanWaitSeconds(nowMs()); }

void setEstop(bool on) {
  cabinet_->control().setEstop(on);
  if (on) relays::allOff();  // ปิดก่อนเลย เพราะ update() อ่านเซนเซอร์ก่อน (เซนเซอร์ไม่ตอบจะช้าเกิน 1 วินาที)
  // ตัดสินใจและสั่งรีเลย์ทันที ไม่รอรอบอ่านเซนเซอร์ถัดไป
  hasPolled_ = false;
  update();
}

bool estopActive() { return cabinet_->control().estop(); }

}  // namespace controller
