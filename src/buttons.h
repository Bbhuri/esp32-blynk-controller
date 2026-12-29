// ปุ่มกดหน้าตู้ 5 ปุ่ม พร้อมกันสัญญาณกระเด้ง (debounce) และกดค้างซ้ำ (auto-repeat)
#pragma once

#include <Arduino.h>

class Button {
 public:
  Button(int pin, const char* name);

  void begin();   // ตั้งขาเป็น INPUT_PULLUP
  void update();  // เรียกบ่อยๆ ใน loop()

  bool isHeld() const { return stable_; }
  uint32_t heldMs() const;  // กดค้างมากี่ ms (0 ถ้าไม่ได้กด)

  bool takePress();   // true หนึ่งครั้งต่อการกดหนึ่งครั้ง (อ่านแล้วเคลียร์)
  bool takeRepeat();  // เหมือน takePress แต่กดค้างเกิน 0.5 วินาทีจะยิงซ้ำทุก 120 ms

  int pin() const { return pin_; }
  const char* name() const { return name_; }

 private:
  int pin_;
  const char* name_;
  bool stable_;      // สถานะหลัง debounce (true = กดอยู่)
  bool lastRaw_;
  bool pressEvent_;
  uint32_t lastChangeMs_;
  uint32_t pressedAtMs_;
  uint32_t lastRepeatMs_;
};

namespace buttons {

extern Button okButton;
extern Button upButton;
extern Button downButton;
extern Button exitButton;
extern Button fanPumpButton;  // ป้ายเดิมบนตู้เขียน Add Device

void begin();   // เริ่มทุกปุ่ม
void update();  // อัปเดตทุกปุ่ม

}  // namespace buttons
