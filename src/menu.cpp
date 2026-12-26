#include "menu.h"

#include <Arduino.h>

#include "buttons.h"
#include "config.h"
#include "lcd_display.h"
#include "relays.h"
#include "sensors.h"
#include "controller.h"
#include "mqtt_link.h"
#include "settings.h"
#include "time_sync.h"
#include "wifi_service.h"

namespace menu {

namespace {

// Manual = หน้าดูสถานะการสั่งเอง, Control = หน้าเดียวกันแต่ปุ่มสั่งพัดลม/ปั๊มจริง (กันกดโดนตอนเลื่อนหน้า)
enum class Screen { Main, Live, Status, Manual, Edit, Control };

// ช่องที่แก้ได้ทั้งหมด: เกณฑ์ 4 ค่า, เวลารดน้ำ/ปั๊ม 3 ค่า, เวลารดน้ำ 6 ช่อง (เลื่อนดูทีละ 4 บรรทัด)
enum Field : uint8_t {
  kFanOff, kFanOn, kPumpOn, kPumpOff, kWaterMin, kMaxRun, kRest,
  kTime0, kTime1, kTime2, kTime3, kTime4, kTime5,
  kCheckSec, kRecordSec, kManualMin, kLostRounds, kFanRest, kFieldCount
};

Screen screen_ = Screen::Main;
uint8_t editField_ = 0;
gl::Config draft_;                      // สำเนาที่กำลังแก้ (ยังไม่บันทึก)
int16_t draftTimes_[gl::kMaxWaterTimes];  // นาทีของวัน หรือ -1 = ไม่ใช้ช่องนี้
uint32_t lastActivityMs_ = 0;
uint32_t lastDrawMs_ = 0;
uint32_t invalidMessageUntilMs_ = 0;
uint32_t noticeUntilMs_ = 0;
char noticeLine_[2][21];
bool addDeviceHandled_ = false;
bool exitHoldHandled_ = false;
bool setHoldHandled_ = false;
bool controlSetHeld_ = false;         // หน้า Control: รอบก่อน Set ถูกกดอยู่ไหม (นับการกดสั้นตอนปล่อย)
gl::Actuator controlTarget_ = gl::kFan;

void notice(const char* l0, const char* l1, uint32_t now, uint32_t ms) {
  snprintf(noticeLine_[0], sizeof(noticeLine_[0]), "%s", l0);
  snprintf(noticeLine_[1], sizeof(noticeLine_[1]), "%s", l1);
  noticeUntilMs_ = now + ms;
}

void showScreen(Screen next) {
  screen_ = next;
  lcd_display::clear();
  lastDrawMs_ = 0;  // บังคับวาดใหม่ทันที
}

void loadDraft() {
  draft_ = controller::currentConfig();
  for (int i = 0; i < gl::kMaxWaterTimes; i++) draftTimes_[i] = i < draft_.waterCount ? draft_.waterTimes[i] : -1;
}

// รวมเวลารดน้ำที่เปิดใช้เข้า config (เรียงและตัดซ้ำให้เอง)
gl::Config draftConfig() {
  gl::Config c = draft_;
  c.waterCount = 0;
  for (int i = 0; i < gl::kMaxWaterTimes; i++)
    if (draftTimes_[i] >= 0) c.waterTimes[c.waterCount++] = (uint16_t)draftTimes_[i];
  gl::normalizeWaterTimes(c);
  return c;
}

float* floatField(uint8_t f) {
  switch (f) {
    case kFanOff: return &draft_.fanOffTempC;
    case kFanOn: return &draft_.fanOnTempC;
    case kPumpOn: return &draft_.pumpOnHumidityPct;
    case kPumpOff: return &draft_.pumpOffHumidityPct;
    case kWaterMin: return &draft_.waterMinutes;
    case kMaxRun: return &draft_.maxRunMinutes;
    default: return &draft_.restMinutes;
  }
}

uint16_t* countField(uint8_t f) {
  switch (f) {
    case kCheckSec: return &draft_.checkSeconds;
    case kRecordSec: return &draft_.recordSeconds;
    case kManualMin: return &draft_.manualMinutes;
    case kLostRounds: return &draft_.lostRounds;
    default: return &draft_.fanRestSeconds;
  }
}

void formatValue(uint8_t f, char* out, size_t size) {
  if (f >= kCheckSec) {
    const char* unit = f <= kRecordSec || f == kFanRest ? "sec" : f == kManualMin ? "min" : "x";
    snprintf(out, size, "%u %s", (unsigned)*countField(f), unit);
  } else if (f >= kTime0) {
    int16_t m = draftTimes_[f - kTime0];
    if (m < 0) snprintf(out, size, "--:--");
    else snprintf(out, size, "%02d:%02d", m / 60, m % 60);
  } else if (f >= kWaterMin) {
    snprintf(out, size, "%.0f min", *floatField(f));
  } else {
    snprintf(out, size, "%.1f", *floatField(f));
  }
}

void stepField(uint8_t f, int direction) {
  if (f >= kCheckSec) {
    int step = f == kFanRest ? 10 : f == kRecordSec ? 5 : 1;
    int lowest = f == kFanRest ? 0 : 1;  // พักพัดลม 0 = ไม่พัก
    int next = (int)*countField(f) + direction * step;
    *countField(f) = (uint16_t)(next < lowest ? lowest : next > 3600 ? 3600 : next);
  } else if (f >= kTime0) {
    int16_t& m = draftTimes_[f - kTime0];
    if (m < 0) m = direction > 0 ? 6 * 60 : 23 * 60 + 45;  // จากปิด: เริ่มที่ 06:00 หรือ 23:45
    else {
      m += direction * 15;
      if (m < 0 || m >= 1440) m = -1;                       // เลยช่วง = ปิดช่องนี้
    }
  } else if (f >= kWaterMin) {
    *floatField(f) += direction * 1.0f;
    if (*floatField(f) < 0) *floatField(f) = 0;
  } else {
    *floatField(f) += direction * config::kEditStep;
  }
}

void drawNotice() {
  lcd_display::printLine(0, noticeLine_[0]);
  lcd_display::printLine(1, noticeLine_[1]);
  lcd_display::printLine(2, "");
  lcd_display::printLine(3, "");
}

void drawMain() {
  const gl::Config& s = controller::currentConfig();
  char line[40];
  snprintf(line, sizeof(line), "Set T: %.1f-%.1f \xDF" "C", s.fanOffTempC, s.fanOnTempC);
  lcd_display::printLine(0, line);
  snprintf(line, sizeof(line), "Set H: %.1f-%.1f %%", s.pumpOnHumidityPct, s.pumpOffHumidityPct);
  lcd_display::printLine(1, line);
  if (controller::estopActive()) {
    lcd_display::printLine(2, "!! EMERGENCY STOP !!");
    lcd_display::printLine(3, "Hold Exit 3s: resume");
    return;
  }
  // (hold) = ผู้ใช้กดปิดค้างไว้ (จากเว็บหรือหน้าตู้)
  lcd_display::printLine(2, relays::pumpIsOn() ? "Pump Status: On" : controller::pumpHeldOff() ? "Pump: Off (hold)" : "Pump Status: Off");
  lcd_display::printLine(3, relays::fanIsOn() ? "Fan Status : On" : controller::fanHeldOff() ? "Fan : Off (hold)" : "Fan Status : Off");
}

void drawLive() {
  char line[40];
  if (controller::sensorsLost() || isnan(sensors::temperatureC())) {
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

// หน้าสถานะระบบ: โหมด เวลา เซิร์ฟเวอร์ เซนเซอร์
void drawStatus() {
  char line[40];
  uint32_t rest = controller::restSeconds();
  if (rest > 0) snprintf(line, sizeof(line), "Mode: %s %lum", controller::modeText(), (unsigned long)((rest + 59) / 60));
  else snprintf(line, sizeof(line), "Mode: %s", controller::modeText());
  lcd_display::printLine(0, line);

  int64_t epoch = time_sync::epochSec();
  if (epoch > 0) {
    time_t local = (time_t)(epoch + time_sync::kTzOffsetMin * 60);
    struct tm parts;
    gmtime_r(&local, &parts);
    snprintf(line, sizeof(line), "Time %02d:%02d %02d/%02d", parts.tm_hour, parts.tm_min, parts.tm_mday, parts.tm_mon + 1);
  } else {
    snprintf(line, sizeof(line), "Time: not synced");
  }
  lcd_display::printLine(1, line);

  const char* link = !mqtt_link::isConfigured() ? "not set" : controller::serverOnline() ? "online" : mqtt_link::isConnected() ? "broker" : "offline";
  snprintf(line, sizeof(line), "Server: %s", link);
  lcd_display::printLine(2, line);
  lcd_display::printLine(3, controller::sensorsLost() ? "Sensors: LOST" : "Sensors: ok");
}

// หนึ่งบรรทัดต่ออุปกรณ์: เปิด/ปิดจริง และใครเป็นคนคุม เช่น ">Fan  Off  rest 45s"
void drawControlRow(uint8_t row, gl::Actuator who, bool selected) {
  bool isFan = who == gl::kFan;
  uint32_t rest = isFan ? controller::fanWaitSeconds() : controller::restSeconds();
  char why[12];
  if (controller::estopActive()) snprintf(why, sizeof(why), "E-STOP");
  else if (controller::isManual(who)) snprintf(why, sizeof(why), (isFan ? controller::fanHeldOff() : controller::pumpHeldOff()) ? "hold" : "manual");
  else if (rest > 60) snprintf(why, sizeof(why), "rest %lum", (unsigned long)((rest + 59) / 60));
  else if (rest > 0) snprintf(why, sizeof(why), "rest %lus", (unsigned long)rest);
  else snprintf(why, sizeof(why), "auto");
  char line[40];
  snprintf(line, sizeof(line), "%c%-5s%-5s%s", selected ? '>' : ' ', isFan ? "Fan" : "Pump",
           (isFan ? relays::fanIsOn() : relays::pumpIsOn()) ? "On" : "Off", why);
  lcd_display::printLine(row, line);
}

void drawControl(bool active) {
  lcd_display::printLine(0, active ? "Up=On  Down=Off" : "Manual control");
  drawControlRow(1, gl::kFan, active && controlTarget_ == gl::kFan);
  drawControlRow(2, gl::kPump, active && controlTarget_ == gl::kPump);
  lcd_display::printLine(3, active ? "Set=next hold=Auto" : "Press Set to start");
}

void drawEdit() {
  if (millis() < invalidMessageUntilMs_) {
    lcd_display::printLine(0, "Invalid values!");
    lcd_display::printLine(1, "Off must be < On");
    lcd_display::printLine(2, "Read 2-60 sec");
    lcd_display::printLine(3, "Record >= read");
    return;
  }
  static const char* const kNames[kFieldCount] = {"FanOff T <", "FanOn  T >", "PumpOn H <", "PumpOff H>", "Water dur",
                                                  "MaxRun",     "Rest",       "Water 1",    "Water 2",    "Water 3",
                                                  "Water 4",    "Water 5",    "Water 6",    "Read every",
                                                  "Record",     "Manual",     "Lost after", "Fan rest"};
  uint8_t top = editField_ < 3 ? 0 : editField_ - 3;  // เลื่อนหน้าต่าง 4 บรรทัดตามเคอร์เซอร์
  char value[16], line[40];
  for (uint8_t row = 0; row < 4; row++) {
    uint8_t f = top + row;
    formatValue(f, value, sizeof(value));
    snprintf(line, sizeof(line), "%c%-10s %8s", f == editField_ ? '>' : ' ', kNames[f], value);
    lcd_display::printLine(row, line);
  }
}

void draw() {
  if (millis() < noticeUntilMs_) {
    drawNotice();
    return;
  }
  switch (screen_) {
    case Screen::Main: drawMain(); break;
    case Screen::Live: drawLive(); break;
    case Screen::Status: drawStatus(); break;
    case Screen::Manual: drawControl(false); break;
    case Screen::Edit: drawEdit(); break;
    case Screen::Control: drawControl(true); break;
  }
}

// Add Device (GPIO32) กดค้าง 3 วินาที -> เปิด Wi-Fi ตั้งค่า (ไม่ลบ Wi-Fi เดิม ไม่รีสตาร์ท)
void handleAddDevice(uint32_t now) {
  Button& button = buttons::addDeviceButton;
  if (!button.isHeld()) addDeviceHandled_ = false;
  if (button.isHeld() && !addDeviceHandled_ && button.heldMs() > config::kAddDeviceHoldMs) {
    addDeviceHandled_ = true;
    wifi_service::requestSetupAp();
    notice("WiFi setup, join:", config::kSetupApSsid, now, config::kSetupApNoticeMs);
    showScreen(screen_);
  }
  button.takePress();  // ทิ้งเหตุการณ์กดสั้น
}

// Exit กดค้าง 3 วินาที (หน้าไหนก็ได้) -> เปิด/ยกเลิกหยุดฉุกเฉิน
void handleExitHold(uint32_t now) {
  Button& button = buttons::exitButton;
  if (!button.isHeld()) exitHoldHandled_ = false;
  if (button.isHeld() && !exitHoldHandled_ && button.heldMs() > config::kEstopHoldMs) {
    exitHoldHandled_ = true;
    bool on = !controller::estopActive();
    controller::setEstop(on);
    notice(on ? "EMERGENCY STOP ON" : "E-STOP released", on ? "Fan and pump off" : "Back to auto", now,
           config::kUiMessageMs);
    showScreen(Screen::Main);
  }
}

// คืน true ถ้ามีการกดปุ่ม (ใช้รีเซ็ตตัวจับเวลา idle)
bool handleBrowse() {
  bool acted = false;
  if (buttons::upButton.takePress()) {
    showScreen(screen_ == Screen::Main ? Screen::Manual : screen_ == Screen::Manual ? Screen::Status : screen_ == Screen::Status ? Screen::Live : Screen::Main);
    acted = true;
  }
  if (buttons::downButton.takePress()) {
    showScreen(screen_ == Screen::Main ? Screen::Live : screen_ == Screen::Live ? Screen::Status : screen_ == Screen::Status ? Screen::Manual : Screen::Main);
    acted = true;
  }
  if (buttons::setButton.takePress()) {
    setHoldHandled_ = true;  // การกดครั้งที่ใช้เข้าหน้า ต้องไม่ถูกนับเป็นคำสั่งในหน้านั้น (บันทึก/Auto)
    if (screen_ == Screen::Manual) {
      controlSetHeld_ = true;
      controlTarget_ = gl::kFan;
      showScreen(Screen::Control);
    } else {
      loadDraft();
      editField_ = 0;
      invalidMessageUntilMs_ = 0;
      showScreen(Screen::Edit);
    }
    acted = true;
  }
  buttons::exitButton.takePress();
  return acted;
}

bool saveDraft(uint32_t now) {
  if (controller::applyConfig(draftConfig())) {
    showScreen(Screen::Main);
    return true;
  }
  invalidMessageUntilMs_ = now + config::kUiMessageMs;
  return false;
}

bool handleEdit(uint32_t now) {
  bool acted = false;
  if (buttons::upButton.takeRepeat()) {
    stepField(editField_, +1);
    acted = true;
  }
  if (buttons::downButton.takeRepeat()) {
    stepField(editField_, -1);
    acted = true;
  }
  Button& set = buttons::setButton;
  if (!set.isHeld()) setHoldHandled_ = false;
  if (set.isHeld() && !setHoldHandled_ && set.heldMs() > config::kSaveHoldMs) {  // ค้าง = บันทึกเลย ไม่ต้องกดจนสุดช่อง
    setHoldHandled_ = true;
    set.takePress();
    saveDraft(now);
    return true;
  }
  if (set.takePress()) {  // ไปช่องถัดไป ช่องสุดท้าย = บันทึก (ถ้ากดค้างจะถูกแปลงเป็นบันทึกเมื่อครบเวลา)
    acted = true;
    if (editField_ < kFieldCount - 1) editField_++;
    else saveDraft(now);
  }
  if (buttons::exitButton.takePress()) {  // ยกเลิก ไม่บันทึก
    showScreen(Screen::Main);
    acted = true;
  }
  if (now - lastActivityMs_ > config::kUiIdleTimeoutMs) showScreen(Screen::Main);
  return acted;
}

void sendManual(gl::ManualAction action, uint32_t now) {
  char line[21];
  switch (controller::manualCommand(controlTarget_, action)) {
    case gl::ManualResult::Done: return;
    case gl::ManualResult::Estop: notice("E-STOP is on", "Hold Exit 3s first", now, config::kUiMessageMs); return;
    case gl::ManualResult::PumpResting:
      snprintf(line, sizeof(line), "Wait %lu min", (unsigned long)((controller::restSeconds() + 59) / 60));
      notice("Pump is resting", line, now, config::kUiMessageMs);
      return;
    case gl::ManualResult::FanResting:
      snprintf(line, sizeof(line), "Wait %lu sec", (unsigned long)controller::fanWaitSeconds());
      notice("Fan is resting", line, now, config::kUiMessageMs);
      return;
  }
}

// Up = เปิด, Down = ปิดค้าง, Set กดสั้น = สลับพัดลม/ปั๊ม, Set ค้าง = กลับเป็นอัตโนมัติ, Exit = ออก (คำสั่งยังมีผล)
bool handleControl(uint32_t now) {
  bool acted = false;
  if (buttons::upButton.takePress()) {
    sendManual(gl::ManualAction::On, now);
    acted = true;
  }
  if (buttons::downButton.takePress()) {
    sendManual(gl::ManualAction::Off, now);
    acted = true;
  }
  Button& set = buttons::setButton;
  set.takePress();  // ใช้จังหวะปล่อยแทน ไม่งั้นกดค้างจะสลับอุปกรณ์ก่อนแล้วสั่งผิดตัว
  if (set.isHeld()) {
    if (!setHoldHandled_ && set.heldMs() > config::kSaveHoldMs) {
      setHoldHandled_ = true;
      sendManual(gl::ManualAction::Auto, now);
      acted = true;
    }
  } else {
    if (controlSetHeld_ && !setHoldHandled_) {
      controlTarget_ = controlTarget_ == gl::kFan ? gl::kPump : gl::kFan;
      acted = true;
    }
    setHoldHandled_ = false;
  }
  controlSetHeld_ = set.isHeld();
  if (buttons::exitButton.takePress() || (!acted && now - lastActivityMs_ > config::kUiIdleTimeoutMs)) {
    showScreen(Screen::Main);
    acted = true;
  }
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
  handleExitHold(now);
  bool acted = screen_ == Screen::Edit ? handleEdit(now) : screen_ == Screen::Control ? handleControl(now) : handleBrowse();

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
