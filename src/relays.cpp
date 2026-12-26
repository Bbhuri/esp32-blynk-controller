#include "relays.h"

#include <Arduino.h>

#include "config.h"

namespace relays {

namespace {
bool fanOn_ = false;
bool pumpOn_ = false;

// on=true คือ "ให้รีเลย์ทำงาน" ถ้าเป็น active-low ต้องสั่งขาเป็น LOW
void writePin(int pin, bool on) { digitalWrite(pin, (on ^ config::kRelayActiveLow) ? HIGH : LOW); }
}  // namespace

void begin() {
  allOff();  // ตั้งระดับ "ปิด" ก่อนเปิดขาเป็น OUTPUT ไม่งั้นขาเป็น LOW (= รีเลย์เปิด) ชั่วขณะ
  pinMode(config::kFanRelayPin, OUTPUT);
  pinMode(config::kPumpRelayPin, OUTPUT);
  allOff();
}

void setFan(bool on) {
  fanOn_ = on;
  writePin(config::kFanRelayPin, on);
}

void setPump(bool on) {
  pumpOn_ = on;
  writePin(config::kPumpRelayPin, on);
}

bool fanIsOn() { return fanOn_; }
bool pumpIsOn() { return pumpOn_; }

void allOff() {
  setFan(false);
  setPump(false);
}

}  // namespace relays
