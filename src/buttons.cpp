#include "buttons.h"

#include "config.h"

Button::Button(int pin, const char* name)
    : pin_(pin),
      name_(name),
      stable_(false),
      lastRaw_(false),
      pressEvent_(false),
      lastChangeMs_(0),
      pressedAtMs_(0),
      lastRepeatMs_(0) {}

void Button::begin() { pinMode(pin_, INPUT_PULLUP); }

void Button::update() {
  bool raw = (digitalRead(pin_) == LOW);  // ต่อลง GND -> กด = LOW
  uint32_t now = millis();

  if (raw != lastRaw_) {
    lastRaw_ = raw;
    lastChangeMs_ = now;
  }
  // ค่านิ่งเกิน debounce ถึงเชื่อว่าเปลี่ยนจริง
  if (now - lastChangeMs_ > config::kButtonDebounceMs && raw != stable_) {
    stable_ = raw;
    if (raw) {
      pressEvent_ = true;
      pressedAtMs_ = now;
      lastRepeatMs_ = now;
      // พิมพ์เลข GPIO จริง ใช้ตรวจว่าปุ่มไหนต่อกับขาไหน
      Serial.printf("ปุ่ม %s ถูกกด (GPIO%d)\n", name_, pin_);
    }
  }
}

uint32_t Button::heldMs() const { return stable_ ? millis() - pressedAtMs_ : 0; }

bool Button::takePress() {
  bool pressed = pressEvent_;
  pressEvent_ = false;
  return pressed;
}

bool Button::takeRepeat() {
  if (takePress()) return true;
  uint32_t now = millis();
  if (stable_ && now - pressedAtMs_ > config::kButtonRepeatDelayMs &&
      now - lastRepeatMs_ > config::kButtonRepeatIntervalMs) {
    lastRepeatMs_ = now;
    return true;
  }
  return false;
}

namespace buttons {

Button setButton(config::kButtonSetPin, "Set/Ok");
Button upButton(config::kButtonUpPin, "Up/+");
Button downButton(config::kButtonDownPin, "Down/-");
Button exitButton(config::kButtonExitPin, "Exit");
Button addDeviceButton(config::kButtonAddDevicePin, "Add Device");

namespace {
Button* const all_[] = {&setButton, &upButton, &downButton, &exitButton, &addDeviceButton};
}

void begin() {
  for (Button* b : all_) b->begin();
}

void update() {
  for (Button* b : all_) b->update();
}

}  // namespace buttons
