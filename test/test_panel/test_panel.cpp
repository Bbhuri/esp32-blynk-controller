// กดปุ่มหน้าตู้ทีละปุ่มผ่านเมนูจริง ต่อกับ gl::Cabinet จริง แล้วดูข้อความบนจอและผลที่ตู้
#include <unity.h>

#include <string.h>

#include <string>

#include "cabinet.h"
#include "panel.h"

using namespace gl;

struct NoServer : Transport {
  bool connected() override { return false; }
  void publish(const char*, const std::string&, bool) override {}
};

struct Rig : PanelHost {
  NoServer transport;
  Cabinet cabinet{&transport};
  Panel panel{this};
  uint32_t now = 1000;
  int64_t epoch = 0;
  int minute = -1;
  int wifiOpened = 0;
  bool readings = true;
  char lcd[kPanelRows][kPanelColumns + 1];

  explicit Rig(float temp = 30, float hum = 50) {
    SensorSample s = {1, true, temp, hum};
    cabinet.tick(now, epoch, 420, &s, 1);
  }
  void view(PanelView& v) override {
    fillFromControl(v, cabinet.control(), now);
    v.haveReading = readings;
    v.tempC = 39.2f; v.humidityPct = 43;
    v.minuteOfDay = minute; v.day = 28; v.month = 12;
    v.sensorCount = 3;
    v.sensors[0] = {1, true, 39.2f, 43.0f};
    v.sensors[1] = {2, false, 0, 0};
    v.sensors[2] = {3, true, -9.5f, 100.0f};
    strcpy(v.network, "IP 192.168.100.125"); strcpy(v.server, "not set"); strcpy(v.mode, "Manual");
  }
  const Config& config() override { return cabinet.control().config(); }
  bool applyConfig(const Config& c) override { return cabinet.setLocalConfig(c, epoch); }
  ManualResult manual(Actuator who, ManualAction a) override {
    return cabinet.manual(who, a, config().manualMinutes * 60.0, now, epoch, 420);
  }
  void openWifiSetup() override { wifiOpened++; }
  const char* wifiSetupLine(int row) override { return row == 1 ? "Controller-Setup" : "x"; }

  // M = จากหน้าหลักเข้าเมนูตั้งค่า (Up แล้ว OK), F = Fan/Pump, S = OK, U = Up, D = Down, E = Exit
  void keys(const char* sequence) {
    for (const char* k = sequence; *k; k++) {
      now += 200;
      if (*k == 'M') {
        panel.press(Key::Up, now);
        panel.press(Key::Ok, now);
        continue;
      }
      panel.press(*k == 'F' ? Key::FanPump : *k == 'S' ? Key::Ok : *k == 'U' ? Key::Up : *k == 'D' ? Key::Down : Key::Exit, now);
    }
  }
  void wait(uint32_t ms) { now += ms; cabinet.run(now, epoch, 420); panel.update(now); }
  const char* line(int row) { panel.render(now, lcd); return lcd[row]; }
};

#define LINE(rig, row, text) TEST_ASSERT_EQUAL_STRING(text, (rig).line(row))

void test_main_pages() {
  Rig r;
  r.minute = 642;
  LINE(r, 0, "39.2C 43%  10:42 1/4");
  LINE(r, 1, "Fan : Off auto");
  LINE(r, 2, "Pump: Off auto");
  LINE(r, 3, "Next water 16:00");
  r.minute = 17 * 60;
  LINE(r, 3, "Next water 07:00");  // หมดรอบวันนี้แล้ว
  r.minute = -1;
  LINE(r, 0, "39.2C 43%  --:-- 1/4");
  LINE(r, 3, "No time:schedule off");
  r.keys("D");
  LINE(r, 0, "SENSORS          2/4");
  LINE(r, 2, "#2 no answer");
  LINE(r, 3, "#3 -9.5C  100.0%");
  r.keys("D");
  LINE(r, 0, "STATUS: Manual   3/4");
  LINE(r, 1, "Time: not synced");
  LINE(r, 2, "IP 192.168.100.125");
  LINE(r, 3, "Server: not set");
  r.keys("S");  // หน้าดูอย่างเดียว Set ไม่ทำอะไร
  LINE(r, 3, "Server: not set");
  r.keys("D");
  LINE(r, 0, "SETTINGS         4/4");
  LINE(r, 2, "Press OK to open");
  r.keys("D");
  LINE(r, 1, "Fan : Off auto");  // วนกลับหน้า 1/4
  r.keys("U");
  LINE(r, 0, "SETTINGS         4/4");
  r.keys("SE");
  LINE(r, 0, "SETTINGS         4/4");  // ถอยทีละชั้น
  r.keys("E");
  LINE(r, 1, "Fan : Off auto");
}

void test_pump_on_from_main_page() {
  Rig r;
  r.keys("S");  // Set ที่หน้าหลักไม่ทำอะไร
  LINE(r, 1, "Fan : Off auto");
  r.keys("FD");
  LINE(r, 0, "Choose device");
  LINE(r, 2, ">Pump Off auto");
  r.keys("S");
  LINE(r, 1, ">Turn ON 5 min");
  TEST_ASSERT_FALSE(r.cabinet.control().pump());  // เข้าหน้าอย่างเดียวต้องยังไม่สั่ง
  r.keys("S");
  TEST_ASSERT_TRUE(r.cabinet.control().pump());
  TEST_ASSERT_FALSE(r.cabinet.control().fan());
  LINE(r, 0, "Pump: On  5m left");
  r.keys("DS");
  TEST_ASSERT_TRUE(r.cabinet.control().heldOff(kPump));
  r.now = 10000;
  LINE(r, 0, "Pump: Off HOLD");
  r.now = 11000;
  LINE(r, 0, "Pump: Off ");  // กะพริบ
  r.keys("DS");
  TEST_ASSERT_FALSE(r.cabinet.control().hasManual(kPump));
  r.keys("E");
  LINE(r, 0, "Choose device");
  r.keys("E");
  LINE(r, 3, "No time:schedule off");
}

void test_refused_commands_say_why() {
  Rig r;
  r.keys("FSS");
  TEST_ASSERT_TRUE(r.cabinet.control().fan());
  r.keys("DSUS");  // ปิดแล้วเปิดทันที
  LINE(r, 0, "Fan is resting");
  TEST_ASSERT_EQUAL_STRING_LEN("Wait ", r.line(1), 5);
  TEST_ASSERT_FALSE(r.cabinet.control().fan());
  r.keys("E");  // ปิดข้อความ ยังอยู่หน้าเดิม
  LINE(r, 1, ">Turn ON 5 min");
  r.cabinet.control().setEstop(true);
  r.keys("S");
  LINE(r, 0, "E-STOP is on");
}

void test_edit_watering_time_and_save() {
  Rig r;
  r.keys("M");
  LINE(r, 0, ">Watering times");
  LINE(r, 3, " Advanced          v");
  r.keys("S");
  LINE(r, 0, ">Time 1      07:00 ");
  LINE(r, 2, " Time 3      --:-- ");
  r.keys("SU");
  LINE(r, 0, ">Time 1     [07:15]");
  TEST_ASSERT_TRUE(r.panel.adjusting());
  r.keys("SDDSU");  // ช่องที่ 3 เริ่มที่ 06:00
  LINE(r, 2, ">Time 3     [06:00]");
  r.keys("SE");
  LINE(r, 0, "Save changes?");
  TEST_ASSERT_EQUAL(420, r.config().waterTimes[0]);  // ยังไม่มีผลก่อนบันทึก
  r.keys("S");
  LINE(r, 0, "Saved");
  TEST_ASSERT_EQUAL(3, r.config().waterCount);
  TEST_ASSERT_EQUAL(360, r.config().waterTimes[0]);
  TEST_ASSERT_EQUAL(435, r.config().waterTimes[1]);
  r.wait(3000);
  LINE(r, 0, ">Watering times");
}

void test_exit_undoes_and_no_change_does_not_ask() {
  Rig r;
  r.keys("MDSSUUE");  // แก้แล้ว Exit = คืนค่าเดิมของช่องนั้น
  LINE(r, 0, ">Fan on  >   36.0C ");
  r.keys("E");
  LINE(r, 1, ">Temp / Humidity");  // ไม่มีอะไรเปลี่ยน จึงไม่ถาม
  r.keys("SSUSEE");               // เปลี่ยนแล้วตอบ Exit = No
  TEST_ASSERT_EQUAL_FLOAT(36, r.config().fanOnTempC);
  LINE(r, 1, ">Temp / Humidity");
  r.keys("SSUSES");  // ตอบ Set = บันทึก
  TEST_ASSERT_EQUAL_FLOAT(36.5f, r.config().fanOnTempC);
  r.keys("EEE");  // ปิดข้อความ, ออกจากเมนู, กลับหน้าหลัก
  LINE(r, 1, "Fan : Off auto");
}

void test_fan_pump_button_works_from_every_page() {
  for (const char* path : {"", "D", "DD", "DDD", "F", "FS", "M", "MS", "MUS"}) {
    Rig r;
    r.keys(path);
    r.keys("F");
    TEST_ASSERT_EQUAL_STRING_MESSAGE("Choose device", r.line(0), path);
    TEST_ASSERT_FALSE(r.cabinet.control().hasManual(kFan) || r.cabinet.control().hasManual(kPump));
    r.keys("E");
    LINE(r, 3, "No time:schedule off");
  }
}

void test_fan_pump_button_asks_before_dropping_edits() {
  Rig r;
  r.keys("MDSSUF");  // กำลังแก้ค่าอยู่
  LINE(r, 0, "Save changes?");
  r.keys("F");  // ต้องตอบก่อน
  LINE(r, 0, "Save changes?");
  r.keys("S");
  LINE(r, 0, "Saved");
  TEST_ASSERT_EQUAL_FLOAT(36.5f, r.config().fanOnTempC);
  r.keys("E");
  LINE(r, 0, "Choose device");
  r.keys("EMDSSUFE");  // ตอบ Exit = ไม่บันทึก
  TEST_ASSERT_EQUAL_FLOAT(36.5f, r.config().fanOnTempC);
  LINE(r, 0, "Choose device");
}

void test_bad_pairs_are_refused_and_point_to_the_field() {
  Rig r;
  r.keys("MDSDS");
  for (int i = 0; i < 6; i++) r.keys("U");  // Fan off 33 -> 36 เท่ากับ Fan on
  r.keys("SES");
  LINE(r, 0, "Not saved");
  LINE(r, 1, "Fan off must be");
  TEST_ASSERT_EQUAL_FLOAT(33, r.config().fanOffTempC);
  r.keys("E");
  LINE(r, 1, ">Fan off <   36.0C ");  // ค่าที่แก้ยังอยู่ ให้แก้ต่อ
  r.keys("SDSES");
  LINE(r, 0, "Saved");
  TEST_ASSERT_EQUAL_FLOAT(35.5f, r.config().fanOffTempC);
}

void test_pump_max_must_exceed_watering() {
  Rig r;
  r.keys("MSUS");  // Up จากช่องแรก = ช่องสุดท้าย (Water for)
  for (int i = 0; i < 5; i++) r.keys("U");
  LINE(r, 3, ">Water for   [10 m]");
  LINE(r, 0, " Time 4      --:-- ^");
  r.keys("SES");
  LINE(r, 1, "Pump max must be");
  r.keys("E");
  LINE(r, 0, ">Pump max     10 m ");  // พาข้ามไปหมวด Limits โดยไม่ทิ้งค่าเดิม
  r.keys("SUSES");
  LINE(r, 0, "Saved");
  TEST_ASSERT_EQUAL_FLOAT(10, r.config().waterMinutes);
  TEST_ASSERT_EQUAL_FLOAT(11, r.config().maxRunMinutes);

  // ค่าที่เว็บตั้งไว้แบบนั้นอยู่แล้ว ต้องไม่ขวางการแก้ค่าอื่น
  Rig w;
  Config c = w.config();
  c.waterMinutes = c.maxRunMinutes;
  TEST_ASSERT_TRUE(w.applyConfig(c));
  w.keys("MDSSUSES");
  TEST_ASSERT_EQUAL_FLOAT(36.5f, w.config().fanOnTempC);
}

void test_every_setting_can_be_changed_at_the_cabinet() {
  static const int kCounts[4] = {7, 4, 3, 4};
  for (int group = 0; group < 4; group++) {
    for (int field = 0; field < kCounts[group]; field++) {
      Rig r;
      Config before = r.config();
      r.keys("M");
      for (int i = 0; i < group; i++) r.keys("D");
      r.keys("S");
      for (int i = 0; i < field; i++) r.keys("D");
      r.keys("SUSES");
      LINE(r, 0, "Saved");
      Config after = r.config();
      after.updatedAtMs = before.updatedAtMs;
      TEST_ASSERT_FALSE(sameConfig(before, after));
    }
  }
}

void test_values_stop_at_valid_limits() {
  static const int kCounts[4] = {7, 4, 3, 4};
  for (const char* direction : {"U", "D"}) {
    for (int group = 0; group < 4; group++) {
      for (int field = 0; field < kCounts[group]; field++) {
        if (group == 0 && field < 6) continue;  // เวลารดน้ำวนผ่าน "ปิด" จึงไม่มีขอบ
        Rig r;
        r.keys("M");
        for (int i = 0; i < group; i++) r.keys("D");
        r.keys("S");
        for (int i = 0; i < field; i++) r.keys("D");
        r.keys("S");
        for (int i = 0; i < 800; i++) r.keys(direction);
        std::string shown;
        for (int row = 0; row < 4; row++) {
          std::string text = r.line(row);
          TEST_ASSERT_TRUE(text.size() <= 20);
          if (text[0] == '>') shown = text;
        }
        TEST_ASSERT_TRUE_MESSAGE(shown.find(']') != std::string::npos, shown.c_str());  // ค่ายาวสุดยังไม่ล้นจอ
        r.keys("SES");
        std::string l0 = r.line(0), l1 = r.line(1);
        TEST_ASSERT_TRUE_MESSAGE(l0 == "Saved" || (l0 == "Not saved" && l1 != "Invalid values"), shown.c_str());
      }
    }
  }
}

void test_idle_returns_to_main_without_saving() {
  Rig r;
  r.keys("MDSSU");
  r.wait(59000);
  TEST_ASSERT_TRUE(r.panel.adjusting());
  r.wait(1000);
  LINE(r, 0, "Not saved");
  TEST_ASSERT_EQUAL_FLOAT(36, r.config().fanOnTempC);
  r.wait(3000);
  LINE(r, 1, "Fan : Off auto");
}

void test_estop_from_any_page() {
  Rig r;
  r.keys("MDSSU");
  r.cabinet.control().setEstop(true);
  r.panel.estopChanged(true, r.now);
  LINE(r, 0, "EMERGENCY STOP ON");
  r.wait(3000);
  LINE(r, 2, "!! EMERGENCY STOP !!");
  LINE(r, 3, "Hold Exit 3s: resume");
  TEST_ASSERT_EQUAL_FLOAT(36, r.config().fanOnTempC);
}

void test_wifi_setup_page() {
  Rig r;
  r.keys("MU");  // Up จากรายการแรก = รายการสุดท้าย
  LINE(r, 3, ">Add Device (WiFi)");
  LINE(r, 0, " Temp / Humidity   ^");
  TEST_ASSERT_EQUAL(0, r.wifiOpened);
  r.keys("S");
  TEST_ASSERT_EQUAL(1, r.wifiOpened);
  LINE(r, 1, "Controller-Setup");
  r.wait(300000);
  LINE(r, 1, "Controller-Setup");  // ไม่หายไประหว่างกรอกในมือถือ
  r.keys("E");
  LINE(r, 3, ">Add Device (WiFi)");
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_main_pages);
  RUN_TEST(test_pump_on_from_main_page);
  RUN_TEST(test_refused_commands_say_why);
  RUN_TEST(test_edit_watering_time_and_save);
  RUN_TEST(test_exit_undoes_and_no_change_does_not_ask);
  RUN_TEST(test_fan_pump_button_works_from_every_page);
  RUN_TEST(test_fan_pump_button_asks_before_dropping_edits);
  RUN_TEST(test_bad_pairs_are_refused_and_point_to_the_field);
  RUN_TEST(test_pump_max_must_exceed_watering);
  RUN_TEST(test_every_setting_can_be_changed_at_the_cabinet);
  RUN_TEST(test_values_stop_at_valid_limits);
  RUN_TEST(test_idle_returns_to_main_without_saving);
  RUN_TEST(test_estop_from_any_page);
  RUN_TEST(test_wifi_setup_page);
  return UNITY_END();
}
