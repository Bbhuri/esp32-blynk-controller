#include "control.h"

#include <stdio.h>
#include <string.h>

namespace gl {

namespace {
// คัดลอกไม่เกินขนาดบัฟเฟอร์ โดยไม่ตัดกลางตัวอักษร UTF-8
void copyText(char* dest, size_t size, const char* src) {
  size_t n = strlen(src);
  if (n > size - 1) {
    n = size - 1;
    while (n > 0 && (src[n] & 0xC0) == 0x80) n--;
  }
  memcpy(dest, src, n);
  dest[n] = '\0';
}
}  // namespace

Control::Control(const Config& config) : config_(config) {
  memset(manual_, 0, sizeof(manual_));
  pumpOnReason_[0] = '\0';
}

void Control::setManual(Actuator who, bool on, uint64_t expiresAtMs) { manual_[who] = {true, on, expiresAtMs}; }
void Control::clearManual(Actuator who) { manual_[who].active = false; }

void Control::setEstop(bool on) {
  estop_ = on;
  manual_[kFan].active = manual_[kPump].active = false;
}

void Control::restoreRest(uint64_t nowMs) { lockedUntilMs_ = nowMs + (uint64_t)(config_.restMinutes * 60000.0f); }

uint32_t Control::lockedSeconds(uint64_t nowMs) const {
  return nowMs < lockedUntilMs_ ? (uint32_t)((lockedUntilMs_ - nowMs) / 1000) : 0;
}

uint32_t Control::fanWaitSeconds(uint64_t nowMs) const {
  if (fan_ || !fanStopped_) return 0;
  uint64_t rest = config_.fanRestSeconds * 1000ULL;
  if (fanCut_) {  // ถูกปิดเพราะเปิดครบเวลา: ใช้เวลาพักที่นานกว่า
    uint64_t cutRest = (uint64_t)(config_.fanCutRestMinutes * 60000.0f);
    if (cutRest > rest) rest = cutRest;
  }
  uint64_t until = fanOffAtMs_ + rest;
  return nowMs < until ? (uint32_t)((until - nowMs + 999) / 1000) : 0;
}

uint32_t Control::manualSeconds(Actuator who, uint64_t nowMs) const {
  const Manual& m = manual_[who];
  return m.active && m.on && nowMs < m.expiresAtMs ? (uint32_t)((m.expiresAtMs - nowMs + 999) / 1000) : 0;
}

uint32_t Control::wateringSeconds(uint64_t nowMs) const {
  return watering_ && nowMs < wateringEndMs() ? (uint32_t)((wateringEndMs() - nowMs + 999) / 1000) : 0;
}

const char* Control::mode(uint64_t nowMs) const {
  if (estop_) return "หยุดฉุกเฉิน";
  if (nowMs < lockedUntilMs_) return "ปั๊มพัก";
  if (manual_[kFan].active || manual_[kPump].active) return "สั่งด้วยผู้ใช้";
  return "อัตโนมัติ";
}

void Control::addEvent(Actuator who, bool on, const char* reason, const char* detail) {
  if (eventCount_ >= kMaxEvents) return;  // คิวเต็ม: ทิ้งใหม่สุด (ผู้เรียกต้องดึงทุกรอบ)
  Event& e = events_[eventCount_++];
  e.actuator = who;
  e.on = on;
  copyText(e.reason, sizeof(e.reason), reason);
  copyText(e.detail, sizeof(e.detail), detail);
}

void Control::addAlert(const char* type, const char* message) {
  if (alertCount_ >= kMaxAlerts) return;
  Alert& a = alerts_[alertCount_++];
  copyText(a.type, sizeof(a.type), type);
  copyText(a.message, sizeof(a.message), message);
}

int Control::takeEvents(Event* out, int max) {
  int n = eventCount_ < max ? eventCount_ : max;
  for (int i = 0; i < n; i++) out[i] = events_[i];
  eventCount_ = 0;
  return n;
}

int Control::takeAlerts(Alert* out, int max) {
  int n = alertCount_ < max ? alertCount_ : max;
  for (int i = 0; i < n; i++) out[i] = alerts_[i];
  alertCount_ = 0;
  return n;
}

void Control::step(uint64_t now, const ClockInfo& clock, const Reading& r) {
  const Config& cfg = config_;
  char text[192];
  bool expired[2] = {false, false};
  for (int i = 0; i < 2; i++) {
    if (manual_[i].active && manual_[i].expiresAtMs != 0 && now >= manual_[i].expiresAtMs) {
      manual_[i].active = false;
      expired[i] = true;
    }
  }

  if (r.lost && !sensorsLost_) addAlert("sensor_lost", "ไม่มีข้อมูลเซนเซอร์ ปิดพัดลม ปั๊มรดตามเวลาเท่านั้น");
  sensorsLost_ = r.lost;

  // เวลารดน้ำ: เริ่มครั้งเดียวต่อนาทีที่ตรงเวลา ต้องซิงก์นาฬิกาแล้วเท่านั้น
  int minuteOfDay = 0;
  if (clock.valid) {
    minuteOfDay = (int)(((clock.localMinute % 1440) + 1440) % 1440);
    bool due = false;
    for (int i = 0; i < cfg.waterCount; i++) due |= (cfg.waterTimes[i] == minuteOfDay);
    if (due && clock.localMinute != lastWaterMinute_) {
      lastWaterMinute_ = clock.localMinute;
      if (estop_ || now < lockedUntilMs_ || heldOff(kPump)) {
        snprintf(text, sizeof(text), "ข้ามรอบรดน้ำ %02d:%02d เพราะ%s", minuteOfDay / 60, minuteOfDay % 60,
                 estop_ ? "หยุดฉุกเฉินอยู่" : heldOff(kPump) ? "ผู้ใช้ปิดปั๊มไว้" : "ปั๊มอยู่ในช่วงพัก");
        addAlert("watering_skipped", text);
      } else {
        watering_ = true;
        wateringSinceMs_ = now;
      }
    }
  }

  // จบรอบแล้วจบเลย: เพิ่มเวลารดทีหลังไม่ปลุกรอบที่จบไปแล้ว
  if (watering_ && now >= wateringEndMs()) watering_ = false;

  bool fanAuto;
  if (r.lost) {
    fanAuto = false;
    humidityDemand_ = false;
  } else {
    if (r.tempC > cfg.fanOnTempC) fanAuto = true;
    else if (r.tempC < cfg.fanOffTempC) fanAuto = false;
    else fanAuto = fan_ || fanWaiting_;
    if (r.humidityPct < cfg.pumpOnHumidityPct) humidityDemand_ = true;
    else if (r.humidityPct > cfg.pumpOffHumidityPct) humidityDemand_ = false;
  }
  bool pumpAuto = humidityDemand_ || watering_;

  bool fan = manual_[kFan].active ? manual_[kFan].on : fanAuto;
  bool pump = manual_[kPump].active ? manual_[kPump].on : pumpAuto;

  // ตัดปั๊มเมื่อทำงานต่อเนื่องครบเวลาสูงสุด แล้วพัก (ใช้กับทุกกรณีรวมคำสั่งผู้ใช้)
  bool cut = false;
  if (pump_ && pumpSinceValid_ && now - pumpSinceMs_ >= (uint64_t)(cfg.maxRunMinutes * 60000.0f)) {
    cut = true;
    lockedUntilMs_ = now + (uint64_t)(cfg.restMinutes * 60000.0f);
    watering_ = false;
    manual_[kPump].active = false;
    snprintf(text, sizeof(text), "ตัดปั๊ม: ทำงานครบ %g นาที พัก %g นาที", cfg.maxRunMinutes, cfg.restMinutes);
    addAlert("pump_cutoff", text);
  }
  if (cut || now < lockedUntilMs_) pump = false;  // cut: หยุดอย่างน้อยหนึ่งรอบแม้ตั้งพัก 0 นาที

  // กันพัดลมเปิดปิดถี่ (ถนอมมอเตอร์และคอนแทคเตอร์) ใช้กับทุกกรณี การปิดทำได้ทันทีเสมอ
  fanWaiting_ = fan && fanWaitSeconds(now) > 0 && !manual_[kFan].active;
  if (fanWaitSeconds(now) > 0) fan = false;

  // พัดลมเปิดต่อเนื่องครบเวลา: ปิดพัก (ใช้กับอัตโนมัติและที่ผู้ใช้กดเปิด) เป็นการทำงานปกติ ไม่สร้างแจ้งเตือน
  bool fanCut = fan && fan_ && cfg.fanMaxRunMinutes > 0 &&
                now - fanSinceMs_ >= (uint64_t)(cfg.fanMaxRunMinutes * 60000.0f);
  if (fanCut) {
    fan = false;
    manual_[kFan].active = false;
    fanWaiting_ = fanAuto;  // จำไว้ว่ายังร้อน พักครบแล้วจึงกลับมาเปิดแม้อุณหภูมิอยู่ช่วงกลาง
  }

  if (estop_) {
    fan = pump = false;
    fanWaiting_ = false;
    fanCut = false;
  }

  if (pump && !pump_) {
    pumpSinceMs_ = now;
    pumpSinceValid_ = true;
  }
  if (!pump) pumpSinceValid_ = false;
  if (fan && !fan_) fanSinceMs_ = now;
  record(fan, pump, minuteOfDay, r, expired, cut, fanCut);
  if (fan_ && !fan) {
    fanStopped_ = true;
    fanOffAtMs_ = now;
    fanCut_ = fanCut;
  }
  fan_ = fan;
  pump_ = pump;
}

void Control::record(bool fan, bool pump, int minuteOfDay, const Reading& r, const bool expired[2],
                     bool cut, bool fanCut) {
  char detail[12];
  if (fan != fan_) {
    if (estop_) addEvent(kFan, fan, "estop", "");
    else if (fanCut) {
      snprintf(detail, sizeof(detail), "%g", config_.fanMaxRunMinutes);
      addEvent(kFan, fan, "fan_cutoff", detail);
    } else if (expired[kFan]) addEvent(kFan, fan, "manual_end", "");
    else if (manual_[kFan].active) addEvent(kFan, fan, "manual", "");
    else if (r.lost) addEvent(kFan, fan, "sensors_lost", "");
    else {
      snprintf(detail, sizeof(detail), "%.1f", r.tempC);
      addEvent(kFan, fan, fan ? "temp_high" : "temp_ok", detail);
    }
  }
  if (pump != pump_) {
    if (estop_) addEvent(kPump, pump, "estop", "");
    else if (cut && !pump) {
      snprintf(detail, sizeof(detail), "%g", config_.maxRunMinutes);
      addEvent(kPump, pump, "cutoff", detail);
    } else if (expired[kPump]) addEvent(kPump, pump, "manual_end", "");
    else if (manual_[kPump].active) addEvent(kPump, pump, "manual", "");
    else if (pump) {
      bool scheduled = watering_;
      copyText(pumpOnReason_, sizeof(pumpOnReason_), scheduled ? "schedule" : "humidity_low");
      if (scheduled) snprintf(detail, sizeof(detail), "%02d:%02d", minuteOfDay / 60, minuteOfDay % 60);
      else snprintf(detail, sizeof(detail), "%.1f", r.humidityPct);
      addEvent(kPump, pump, pumpOnReason_, detail);
    } else {
      bool ended = strcmp(pumpOnReason_, "schedule") == 0;
      detail[0] = '\0';
      if (!ended && !r.lost) snprintf(detail, sizeof(detail), "%.1f", r.humidityPct);
      addEvent(kPump, pump, ended ? "schedule_end" : "humidity_ok", detail);
    }
  }
}

}  // namespace gl
