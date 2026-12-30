#include "panel.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

namespace gl {

namespace {

constexpr int kPages = 4;                 // หน้าที่ Up/Down สลับ
constexpr uint32_t kNoticeMs = 3000;
constexpr uint32_t kIdleMs = 60000;       // ไม่แตะปุ่ม 1 นาที = กลับหน้าหลัก
constexpr uint32_t kWifiIdleMs = 600000;  // หน้าตั้งค่า Wi-Fi ค้างไว้ 10 นาที เท่ากับเวลาที่เปิด Wi-Fi ให้

enum Field : uint8_t {
  kTime0, kTime1, kTime2, kTime3, kTime4, kTime5, kWaterFor,
  kFanOn, kFanOff, kPumpOn, kPumpOff,
  kPumpMax, kPumpRest, kFanMax, kFanBreak, kFanWait,
  kManualOn, kReadEvery, kRecord, kLostAfter,
  kFieldCount
};

struct FieldInfo {
  const char* name;  // ไม่เกิน 10 ตัว
  const char* unit;
  float step, lowest, highest;  // ช่วงเดียวกับ validate()
};

const FieldInfo kFields[kFieldCount] = {
    {"Time 1", "", 15, 0, 0},      {"Time 2", "", 15, 0, 0},       {"Time 3", "", 15, 0, 0},
    {"Time 4", "", 15, 0, 0},      {"Time 5", "", 15, 0, 0},       {"Time 6", "", 15, 0, 0},
    {"Water for", " m", 1, 1, 120},
    {"Fan on  >", "C", 0.5f, -9.5f, 79.5f}, {"Fan off <", "C", 0.5f, -9.5f, 79.5f},
    {"Pump on <", "%", 0.5f, 0, 100},       {"Pump off >", "%", 0.5f, 0, 100},
    {"Pump max", " m", 1, 1, 120}, {"Pump rest", " m", 5, 0, 720},
    {"Fan max", " m", 5, 0, 1440}, {"Fan break", " m", 1, 1, 60}, {"Fan wait", " s", 10, 0, 600},
    {"Manual on", " m", 1, 1, 120},
    {"Read every", " s", 1, 2, 60}, {"Record", " s", 5, 5, 3600},   {"Lost after", " x", 1, 1, 10},
};

struct Group { const char* name; uint8_t first, count; };
constexpr int kGroupCount = 4;
const Group kGroups[kGroupCount] = {
    {"Watering times", kTime0, 7},
    {"Temp / Humidity", kFanOn, 4},
    {"Limits", kPumpMax, 5},
    {"Advanced", kManualOn, 4},
};
constexpr int kMenuCount = kGroupCount + 1;  // หมวดทั้งหมด + WiFi setup

const char* const kDeviceNames[2] = {"Fan", "Pump"};

void put(char* row, const char* text) { snprintf(row, kPanelColumns + 1, "%s", text); }

// ให้เห็นว่ามีรายการต่อด้านบน/ล่าง: ใส่ ^ หรือ v ที่ช่องสุดท้าย
void mark(char* row, char symbol) {
  size_t n = strlen(row);
  while (n < (size_t)kPanelColumns) row[n++] = ' ';
  row[kPanelColumns] = '\0';
  row[kPanelColumns - 1] = symbol;
}

// เลขหน้า 1/4 มุมขวาบน ตำแหน่งเดียวกันทุกหน้า
void pageNumber(char* row, int page) {
  size_t n = strlen(row);
  while (n < (size_t)kPanelColumns) row[n++] = ' ';
  row[kPanelColumns - 3] = (char)('0' + page);
  row[kPanelColumns - 2] = '/';
  row[kPanelColumns - 1] = (char)('0' + kPages);
  row[kPanelColumns] = '\0';
}

int windowTop(int cursor, int count, int rows) {
  int top = cursor - rows + 1;
  if (top > count - rows) top = count - rows;
  return top < 0 ? 0 : top;
}

unsigned long minutesUp(uint32_t sec) { return (unsigned long)((sec + 59) / 60); }

// ใครคุมอยู่ และเหลือเวลาเท่าไร เช่น "auto" "4m left" "rest 45s" (ไม่เกิน 10 ตัว)
void reason(const PanelView& v, int who, bool blinkOff, char* out, size_t size) {
  const ActuatorView& a = v.actuators[who];
  if (v.estop) snprintf(out, size, "E-STOP");
  else if (a.hold) snprintf(out, size, "%s", blinkOff ? "" : "HOLD");
  else if (a.restSec > 60) snprintf(out, size, "rest %lum", minutesUp(a.restSec));
  else if (a.restSec > 0) snprintf(out, size, "rest %lus", (unsigned long)a.restSec);
  else if (a.manualSec > 0) snprintf(out, size, "%lum left", minutesUp(a.manualSec));
  else if (a.on && a.waterSec > 0) snprintf(out, size, "water %lum", minutesUp(a.waterSec));
  else snprintf(out, size, "auto");
}

void deviceRow(const PanelView& v, int who, const char* prefix, const char* separator, bool blinkOff, char* row) {
  char why[16], text[48];
  reason(v, who, blinkOff, why, sizeof(why));
  snprintf(text, sizeof(text), "%s%-4s%s %-3s %s", prefix, kDeviceNames[who], separator,
           v.actuators[who].on ? "On" : "Off", why);
  put(row, text);
}

}  // namespace

void fillFromControl(PanelView& v, const Control& c, uint64_t now) {
  v.estop = c.estop();
  v.sensorsLost = c.sensorsLost();
  v.actuators[kFan] = {c.fan(), c.heldOff(kFan), c.fanWaitSeconds(now), c.manualSeconds(kFan, now), 0};
  v.actuators[kPump] = {c.pump(), c.heldOff(kPump), c.lockedSeconds(now), c.manualSeconds(kPump, now),
                        c.wateringSeconds(now)};
}

// ---------- ค่าที่แก้ได้ ----------

float Panel::getField(uint8_t f) const {
  if (f <= kTime5) return times_[f];
  switch (f) {
    case kWaterFor: return draft_.waterMinutes;
    case kFanOn: return draft_.fanOnTempC;
    case kFanOff: return draft_.fanOffTempC;
    case kPumpOn: return draft_.pumpOnHumidityPct;
    case kPumpOff: return draft_.pumpOffHumidityPct;
    case kPumpMax: return draft_.maxRunMinutes;
    case kPumpRest: return draft_.restMinutes;
    case kFanMax: return draft_.fanMaxRunMinutes;
    case kFanBreak: return draft_.fanCutRestMinutes;
    case kManualOn: return draft_.manualMinutes;
    case kFanWait: return draft_.fanRestSeconds;
    case kReadEvery: return draft_.checkSeconds;
    case kRecord: return draft_.recordSeconds;
    default: return draft_.lostRounds;
  }
}

void Panel::setField(uint8_t f, float value) {
  if (f <= kTime5) {
    times_[f] = (int16_t)value;
    return;
  }
  switch (f) {
    case kWaterFor: draft_.waterMinutes = value; break;
    case kFanOn: draft_.fanOnTempC = value; break;
    case kFanOff: draft_.fanOffTempC = value; break;
    case kPumpOn: draft_.pumpOnHumidityPct = value; break;
    case kPumpOff: draft_.pumpOffHumidityPct = value; break;
    case kPumpMax: draft_.maxRunMinutes = value; break;
    case kPumpRest: draft_.restMinutes = value; break;
    case kFanMax: draft_.fanMaxRunMinutes = value; break;
    case kFanBreak: draft_.fanCutRestMinutes = value; break;
    case kManualOn: draft_.manualMinutes = (uint16_t)value; break;
    case kFanWait: draft_.fanRestSeconds = (uint16_t)value; break;
    case kReadEvery: draft_.checkSeconds = (uint16_t)value; break;
    case kRecord: draft_.recordSeconds = (uint16_t)value; break;
    default: draft_.lostRounds = (uint16_t)value; break;
  }
}

void Panel::stepField(uint8_t f, int direction) {
  const FieldInfo& info = kFields[f];
  float value = getField(f);
  if (f <= kTime5) {
    if (value < 0) value = direction > 0 ? 6 * 60 : 23 * 60 + 45;  // จากปิด: เริ่มที่ 06:00 หรือ 23:45
    else {
      value += direction * info.step;
      if (value < 0 || value >= 1440) value = -1;                  // เลยช่วง = ปิดช่องนี้
    }
  } else {
    value += direction * info.step;
    if (value < info.lowest) value = info.lowest;
    if (value > info.highest) value = info.highest;
  }
  setField(f, value);
}

void Panel::formatField(uint8_t f, char* out, int size) const {
  float value = getField(f);
  if (f <= kTime5) {
    if (value < 0) snprintf(out, size, "--:--");
    else snprintf(out, size, "%02d:%02d", (int)value / 60, (int)value % 60);
  } else if (f == kFanMax && value == 0) {
    snprintf(out, size, "no limit");
  } else {
    bool decimal = (f >= kFanOn && f <= kPumpOff) || value != floorf(value);  // เว็บตั้งนาทีเป็นทศนิยมได้
    snprintf(out, size, "%.*f%s", decimal ? 1 : 0, value, kFields[f].unit);
  }
}

Config Panel::draftConfig() const {
  Config c = draft_;
  c.waterCount = 0;
  for (int i = 0; i < kMaxWaterTimes; i++)
    if (times_[i] >= 0) c.waterTimes[c.waterCount++] = (uint16_t)times_[i];
  normalizeWaterTimes(c);
  return c;
}

bool Panel::dirty() const { return !sameConfig(draftConfig(), base_); }

// ---------- เปลี่ยนหน้า ----------

void Panel::go(Screen screen, int cursor) {
  screen_ = screen;
  cursor_ = cursor;
  editing_ = false;
}

void Panel::say(const char* l0, const char* l1, const char* l2, uint32_t now) {
  put(notice_[0], l0);
  put(notice_[1], l1);
  put(notice_[2], l2);
  noticeOn_ = true;
  noticeAtMs_ = now;
}

void Panel::move(Key key, int count) { cursor_ = (cursor_ + (key == Key::Down ? 1 : count - 1)) % count; }

void Panel::openGroup(int group) {
  base_ = draft_ = host_->config();
  for (int i = 0; i < kMaxWaterTimes; i++) times_[i] = i < draft_.waterCount ? (int16_t)draft_.waterTimes[i] : -1;
  group_ = group;
  go(Screen::Group);
}

void Panel::leaveGroup(bool toDevice) {
  toDevice_ = toDevice;
  if (dirty()) go(Screen::Save);
  else finishLeaving();
}

void Panel::finishLeaving() {
  if (toDevice_) go(Screen::Device);
  else go(Screen::Menu, group_);
}

// ไม่ผ่านการตรวจ: บอกว่าผิดตรงไหน แล้วพาไปช่องนั้น ค่าที่แก้ไว้ยังอยู่
void Panel::save(uint32_t now) {
  Config c = draftConfig();
  const char *l1 = nullptr, *l2 = "";
  int group = group_;
  uint8_t field = 0;
  if (c.fanOffTempC >= c.fanOnTempC) {
    l1 = "Fan off must be"; l2 = "lower than Fan on"; group = 1; field = kFanOff;
  } else if (c.pumpOnHumidityPct >= c.pumpOffHumidityPct) {
    l1 = "Pump on must be"; l2 = "lower than Pump off"; group = 1; field = kPumpOn;
  } else if (c.maxRunMinutes <= c.waterMinutes &&
             (c.maxRunMinutes != base_.maxRunMinutes || c.waterMinutes != base_.waterMinutes)) {
    // รดครบเวลาพร้อมถูกตัด = ปั๊มถูกบังคับพักทุกครั้ง (เว็บยอมให้ตั้ง จึงเตือนเฉพาะเมื่อแก้สองค่านี้)
    l1 = "Pump max must be"; l2 = "more than Water for"; group = 2; field = kPumpMax;
  } else if (c.recordSeconds < c.checkSeconds) {
    l1 = "Record must not be"; l2 = "below Read every"; group = 3; field = kRecord;
  }
  if (l1) {
    group_ = group;
    go(Screen::Group, field - kGroups[group].first);
    say("Not saved", l1, l2, now);
  } else if (!host_->applyConfig(c)) {
    go(Screen::Group);
    say("Not saved", "Invalid values", "", now);
  } else {
    finishLeaving();
    say("Saved", "", "", now);
  }
}

void Panel::act(uint32_t now) {
  static const ManualAction kActions[3] = {ManualAction::On, ManualAction::Off, ManualAction::Auto};
  ManualResult result = host_->manual(device_, kActions[cursor_]);
  if (result == ManualResult::Done) return;  // บรรทัดบนสุดแสดงสถานะใหม่อยู่แล้ว
  if (result == ManualResult::Estop) {
    say("E-STOP is on", "Hold Exit 3s first", "", now);
    return;
  }
  PanelView v = {};
  host_->view(v);
  uint32_t rest = v.actuators[device_].restSec;
  char wait[24];
  if (rest > 60) snprintf(wait, sizeof(wait), "Wait %lu min", minutesUp(rest));
  else snprintf(wait, sizeof(wait), "Wait %lu sec", (unsigned long)rest);
  say(device_ == kFan ? "Fan is resting" : "Pump is resting", wait, "", now);
}

void Panel::estopChanged(bool on, uint32_t now) {
  lastKeyMs_ = now;
  go(Screen::Main);
  if (on) say("EMERGENCY STOP ON", "Fan and pump off", "", now);
  else say("E-STOP released", "Back to auto", "", now);
}

void Panel::update(uint32_t now) {
  if (noticeOn_ && now - noticeAtMs_ >= kNoticeMs) noticeOn_ = false;
  if ((int)screen_ < kPages) return;
  if (now - lastKeyMs_ < (screen_ == Screen::Wifi ? kWifiIdleMs : kIdleMs)) return;
  bool lost = (screen_ == Screen::Group || screen_ == Screen::Save) && dirty();
  go(Screen::Main);
  if (lost) say("Not saved", "No key for 1 min", "", now);
}

void Panel::press(Key key, uint32_t now) {
  lastKeyMs_ = now;
  if (noticeOn_) {  // กดปุ่มใดก็ได้เพื่อปิดข้อความ
    noticeOn_ = false;
    return;
  }
  if (key == Key::FanPump) {  // จากหน้าไหนก็ได้ ถ้าแก้ค่าค้างอยู่ให้ถามบันทึกก่อน
    if (screen_ == Screen::Group) leaveGroup(true);
    else if (screen_ != Screen::Save) go(Screen::Device);
    return;
  }
  bool arrow = key == Key::Up || key == Key::Down;
  switch (screen_) {
    case Screen::Main:
    case Screen::Sensors:
    case Screen::Status:
    case Screen::Settings:
      if (key == Key::Ok) {  // ใช้เฉพาะหน้าตั้งค่า หน้าอื่นดูอย่างเดียว
        if (screen_ == Screen::Settings) go(Screen::Menu);
      } else if (key == Key::Exit) go(Screen::Main);
      else go((Screen)(((int)screen_ + (key == Key::Down ? 1 : kPages - 1)) % kPages));
      return;

    case Screen::Device:
      if (arrow) move(key, 2);
      else if (key == Key::Ok) {
        device_ = cursor_ == 0 ? kFan : kPump;
        go(Screen::Action);
      } else go(Screen::Main);
      return;

    case Screen::Action:
      if (arrow) move(key, 3);
      else if (key == Key::Ok) act(now);
      else go(Screen::Device, device_);
      return;

    case Screen::Menu:
      if (arrow) move(key, kMenuCount);
      else if (key == Key::Exit) go(Screen::Settings);
      else if (cursor_ < kGroupCount) openGroup(cursor_);
      else {
        host_->openWifiSetup();
        go(Screen::Wifi);
      }
      return;

    case Screen::Group: {
      uint8_t field = kGroups[group_].first + cursor_;
      if (editing_) {
        if (arrow) stepField(field, key == Key::Up ? 1 : -1);
        else {
          if (key == Key::Exit) setField(field, before_);
          editing_ = false;
        }
      } else if (arrow) move(key, kGroups[group_].count);
      else if (key == Key::Ok) {
        before_ = getField(field);
        editing_ = true;
      } else leaveGroup(false);
      return;
    }

    case Screen::Save:
      if (key == Key::Ok) save(now);
      else if (key == Key::Exit) finishLeaving();
      return;

    case Screen::Wifi:
      if (key == Key::Exit) go(Screen::Menu, kGroupCount);
      return;
  }
}

// ---------- วาดจอ ----------

void Panel::render(uint32_t now, char out[kPanelRows][kPanelColumns + 1]) {
  for (int i = 0; i < kPanelRows; i++) out[i][0] = '\0';
  if (noticeOn_) {
    for (int i = 0; i < 3; i++) put(out[i], notice_[i]);
    return;
  }
  char text[64];
  PanelView v = {};
  host_->view(v);
  const Config& cfg = host_->config();
  bool blinkOff = (now / 1000) % 2 == 1;  // "HOLD" กะพริบ กันลืมว่าปิดค้างไว้
  char clock[6] = "--:--";
  if (v.minuteOfDay >= 0) snprintf(clock, sizeof(clock), "%02u:%02u", (unsigned)v.minuteOfDay / 60 % 24, (unsigned)v.minuteOfDay % 60);

  switch (screen_) {
    case Screen::Main: {
      char climate[24];
      if (v.sensorsLost) snprintf(climate, sizeof(climate), "NO SENSOR");
      else if (!v.haveReading) snprintf(climate, sizeof(climate), "--.-C --%%");
      else snprintf(climate, sizeof(climate), "%.1fC %.0f%%", v.tempC, v.humidityPct);
      snprintf(text, sizeof(text), "%-10s %s", climate, clock);
      put(out[0], text);
      pageNumber(out[0], 1);
      if (v.estop) {
        put(out[2], "!! EMERGENCY STOP !!");
        put(out[3], "Hold Exit 3s: resume");
        return;
      }
      deviceRow(v, kFan, "", ":", blinkOff, out[1]);
      deviceRow(v, kPump, "", ":", blinkOff, out[2]);
      if (cfg.waterCount == 0) put(out[3], "No watering time");
      else if (v.minuteOfDay < 0) put(out[3], "No time:schedule off");  // ไม่มีเวลาจริง จึงไม่รดตามเวลา
      else {
        int next = cfg.waterTimes[0];
        for (int i = cfg.waterCount - 1; i >= 0; i--)
          if (cfg.waterTimes[i] > v.minuteOfDay) next = cfg.waterTimes[i];
        snprintf(text, sizeof(text), "Next water %02d:%02d", next / 60, next % 60);
        put(out[3], text);
      }
      return;
    }

    case Screen::Sensors:
      put(out[0], "SENSORS");
      for (int i = 0; i < 3 && i < v.sensorCount; i++) {
        const SensorSample& s = v.sensors[i];
        if (s.ok) snprintf(text, sizeof(text), "#%d %.1fC  %.1f%%", s.addr, s.tempC, s.humidityPct);
        else snprintf(text, sizeof(text), "#%d no answer", s.addr);
        put(out[i + 1], text);
      }
      pageNumber(out[0], 2);
      return;

    case Screen::Status:
      snprintf(text, sizeof(text), "STATUS: %s", v.mode);
      put(out[0], text);
      if (v.minuteOfDay >= 0) snprintf(text, sizeof(text), "Time %s  %02d/%02d", clock, v.day, v.month);
      else snprintf(text, sizeof(text), "Time: not synced");
      put(out[1], text);
      put(out[2], v.network);
      snprintf(text, sizeof(text), "Server: %s", v.server);
      put(out[3], text);
      pageNumber(out[0], 3);
      return;

    case Screen::Settings:
      put(out[0], "SETTINGS");
      put(out[2], "Press OK to open");
      pageNumber(out[0], 4);
      return;

    case Screen::Device:
      put(out[0], "Choose device");
      for (int i = 0; i < 2; i++) deviceRow(v, i, cursor_ == i ? ">" : " ", "", blinkOff, out[i + 1]);
      return;

    case Screen::Action:
      deviceRow(v, device_, "", ":", blinkOff, out[0]);
      snprintf(text, sizeof(text), "%cTurn ON %u min", cursor_ == 0 ? '>' : ' ', (unsigned)cfg.manualMinutes);
      put(out[1], text);
      put(out[2], cursor_ == 1 ? ">Turn OFF (hold)" : " Turn OFF (hold)");
      put(out[3], cursor_ == 2 ? ">Auto" : " Auto");
      return;

    case Screen::Menu:
    case Screen::Group: {
      bool menu = screen_ == Screen::Menu;
      int count = menu ? kMenuCount : kGroups[group_].count;
      int top = windowTop(cursor_, count, kPanelRows);
      for (int row = 0; row < kPanelRows && top + row < count; row++) {
        int i = top + row;
        char pointer = i == cursor_ ? '>' : ' ';
        if (menu) {
          snprintf(text, sizeof(text), "%c%s", pointer, i < kGroupCount ? kGroups[i].name : "Add Device (WiFi)");
        } else {
          uint8_t field = kGroups[group_].first + i;
          char value[16], shown[20];
          formatField(field, value, sizeof(value));
          bool open = editing_ && i == cursor_;
          snprintf(shown, sizeof(shown), open ? "[%s]" : " %s ", value);
          int width = 18 - (int)strlen(kFields[field].name);  // ช่องที่ 20 เว้นไว้ให้ ^ v
          snprintf(text, sizeof(text), "%c%s%*s", pointer, kFields[field].name, width, shown);
        }
        put(out[row], text);
      }
      if (top > 0) mark(out[0], '^');
      if (top + kPanelRows < count) mark(out[kPanelRows - 1], 'v');
      return;
    }

    case Screen::Save:
      put(out[0], "Save changes?");
      put(out[2], "OK   = Yes");
      put(out[3], "Exit = No");
      return;

    case Screen::Wifi:
      for (int i = 0; i < kPanelRows; i++) put(out[i], host_->wifiSetupLine(i));
      return;
  }
}

}  // namespace gl
