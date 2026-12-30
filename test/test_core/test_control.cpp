#include <unity.h>

#include <math.h>
#include <string.h>

#include <initializer_list>

#include "config_model.h"
#include "control.h"

using namespace gl;

static const int64_t kDay = 20000LL * 1440;  // วันใดวันหนึ่ง
static ClockInfo at(int hour, int minute, int64_t dayOffset = 0) {
  return {true, kDay + dayOffset * 1440 + hour * 60 + minute};
}
static const ClockInfo kNoClock = {false, 0};
static Reading ok(float t, float h) { return {false, t, h}; }
static const Reading kLost = {true, NAN, NAN};
static uint64_t sec(double s) { return (uint64_t)(s * 1000); }

struct Got { int actuator; bool on; char reason[16]; char detail[12]; };
static int drain(Control& c, Got* out, int max = 8) {
  Event e[kMaxEvents];
  int n = c.takeEvents(e, kMaxEvents);
  for (int i = 0; i < n && i < max; i++) {
    out[i].actuator = e[i].actuator; out[i].on = e[i].on;
    strcpy(out[i].reason, e[i].reason); strcpy(out[i].detail, e[i].detail);
  }
  return n;
}
static bool hasAlert(Control& c, const char* type) {
  Alert a[kMaxAlerts];
  int n = c.takeAlerts(a, kMaxAlerts);
  for (int i = 0; i < n; i++) if (strcmp(a[i].type, type) == 0) return true;
  return false;
}

void test_defaults_are_valid() {
  Config c = defaultConfig();
  TEST_ASSERT_NULL(validate(c));
  c.fanOffTempC = 40;
  TEST_ASSERT_NOT_NULL(validate(c));
  c = defaultConfig(); c.waterTimes[1] = c.waterTimes[0];
  TEST_ASSERT_NOT_NULL(validate(c));
  normalizeWaterTimes(c);
  TEST_ASSERT_EQUAL(1, c.waterCount);
  TEST_ASSERT_EQUAL(420, parseClock("07:00"));
  TEST_ASSERT_EQUAL(-1, parseClock("25:00"));
  TEST_ASSERT_EQUAL(-1, parseClock("7:00"));
}

void test_fan_hysteresis_and_events() {
  Control c;
  c.step(0, at(10, 0), ok(32, 50));
  Got g[8];
  TEST_ASSERT_EQUAL(0, drain(c, g));
  c.step(sec(10), at(10, 0), ok(37.24f, 50));
  TEST_ASSERT_TRUE(c.fan());
  TEST_ASSERT_EQUAL(1, drain(c, g));
  TEST_ASSERT_EQUAL_STRING("temp_high", g[0].reason);
  TEST_ASSERT_EQUAL_STRING("37.2", g[0].detail);
  c.step(sec(20), at(10, 0), ok(34, 50));
  TEST_ASSERT_TRUE(c.fan());  // อยู่ในช่วงกลาง คงเดิม
  TEST_ASSERT_EQUAL(0, drain(c, g));
  c.step(sec(30), at(10, 0), ok(32, 50));
  TEST_ASSERT_FALSE(c.fan());
  drain(c, g);
  TEST_ASSERT_EQUAL_STRING("temp_ok", g[0].reason);
}

void test_pump_schedule_vs_humidity() {
  Control c;
  Got g[8];
  c.step(0, at(7, 0), ok(30, 50));
  TEST_ASSERT_TRUE(c.pump());
  drain(c, g);
  TEST_ASSERT_EQUAL_STRING("schedule", g[0].reason);
  TEST_ASSERT_EQUAL_STRING("07:00", g[0].detail);
  c.step(sec(301), at(7, 5), ok(30, 50));
  TEST_ASSERT_FALSE(c.pump());
  drain(c, g);
  TEST_ASSERT_EQUAL_STRING("schedule_end", g[0].reason);
  c.step(sec(400), at(10, 0), ok(30, 20));
  drain(c, g);
  TEST_ASSERT_EQUAL_STRING("humidity_low", g[0].reason);
  c.step(sec(410), at(10, 0), ok(30, 45));
  drain(c, g);
  TEST_ASSERT_EQUAL_STRING("humidity_ok", g[0].reason);
}

void test_schedule_starts_once_per_minute() {
  Control c;
  c.step(0, at(7, 0), ok(30, 50));
  c.step(sec(301), at(7, 5), ok(30, 50));
  TEST_ASSERT_FALSE(c.pump());
  c.step(sec(302), at(7, 0), ok(30, 50));  // นาทีเดิมไม่เริ่มซ้ำ (เช่นนาฬิกาปรับถอยหลัง)
  TEST_ASSERT_FALSE(c.pump());
  c.step(sec(400), at(7, 0, 1), ok(30, 50));  // วันถัดไปเริ่มใหม่
  TEST_ASSERT_TRUE(c.pump());
}

void test_watering_length_change_applies_to_current_round() {
  for (float minutes : {5.0f, 8.0f, 2.0f}) {  // เริ่มรด 10 นาที ผ่านไป 3 นาทีแล้วแก้
    Config cfg = defaultConfig();
    cfg.waterMinutes = 10; cfg.maxRunMinutes = 15;
    Control c(cfg);
    c.step(0, at(7, 0), ok(30, 50));
    c.step(sec(180), at(7, 3), ok(30, 50));
    TEST_ASSERT_EQUAL(420, c.wateringSeconds(sec(180)));
    cfg.waterMinutes = minutes;
    c.setConfig(cfg);
    c.step(sec(181), at(7, 3), ok(30, 50));
    TEST_ASSERT_EQUAL(minutes > 3, c.pump());  // สั้นกว่าที่รดไปแล้ว = หยุดเลย
    if (minutes > 3) {
      c.step(sec(minutes * 60 - 1), at(7, 4), ok(30, 50));
      TEST_ASSERT_TRUE(c.pump());
      c.step(sec(minutes * 60), at(7, 5), ok(30, 50));
    }
    TEST_ASSERT_FALSE(c.pump());
    cfg.waterMinutes = 14;  // รอบที่จบแล้วไม่กลับมารดต่อ
    c.setConfig(cfg);
    c.step(sec(minutes * 60 + 181), at(7, 9), ok(30, 50));
    TEST_ASSERT_FALSE(c.pump());
  }
}

void test_no_schedule_without_clock() {
  Control c;
  c.step(0, kNoClock, ok(30, 50));
  TEST_ASSERT_FALSE(c.pump());
}

void test_cutoff_then_rest() {
  Control c;
  Got g[8];
  c.step(0, at(10, 0), ok(30, 20));
  TEST_ASSERT_TRUE(c.pump());
  drain(c, g);
  c.step(sec(600), at(10, 10), ok(30, 20));
  TEST_ASSERT_FALSE(c.pump());
  TEST_ASSERT_TRUE(hasAlert(c, "pump_cutoff"));
  TEST_ASSERT_TRUE(c.resting(sec(600)));
  TEST_ASSERT_EQUAL(3600, c.lockedSeconds(sec(600)));
  drain(c, g);
  TEST_ASSERT_EQUAL_STRING("cutoff", g[0].reason);
  TEST_ASSERT_EQUAL_STRING("10", g[0].detail);
  c.step(sec(1200), at(10, 20), ok(30, 20));
  TEST_ASSERT_FALSE(c.pump());  // ยังพัก แม้ความชื้นต่ำ
  c.step(sec(600 + 3600), at(11, 10), ok(30, 20));
  TEST_ASSERT_TRUE(c.pump());
}

void test_cutoff_with_zero_rest_stops_one_round() {
  Config cfg = defaultConfig(); cfg.restMinutes = 0;
  Control c(cfg);
  c.step(0, at(10, 0), ok(30, 20));
  c.step(sec(600), at(10, 10), ok(30, 20));
  TEST_ASSERT_FALSE(c.pump());
  c.step(sec(610), at(10, 10), ok(30, 20));
  TEST_ASSERT_TRUE(c.pump());
}

void test_manual_expires_and_estop_overrides() {
  Config noRest = defaultConfig();
  noRest.fanRestSeconds = 0;  // ข้อนี้ทดสอบคำสั่งและหยุดฉุกเฉิน ไม่ใช่การพักพัดลม
  Control c(noRest);
  Got g[8];
  c.step(0, at(10, 0), ok(30, 50));
  c.setManual(kFan, true, sec(700));
  c.step(sec(601), at(10, 10), ok(30, 50));
  TEST_ASSERT_TRUE(c.fan());
  c.step(sec(700), at(10, 11), ok(30, 50));
  TEST_ASSERT_FALSE(c.fan());
  int n = drain(c, g);
  TEST_ASSERT_EQUAL(2, n);
  TEST_ASSERT_EQUAL_STRING("manual", g[0].reason);
  TEST_ASSERT_EQUAL_STRING("manual_end", g[1].reason);
  c.step(sec(701), at(10, 11), ok(40, 50));
  TEST_ASSERT_TRUE(c.fan());
  drain(c, g);
  c.setEstop(true);
  c.step(sec(702), at(10, 11), ok(40, 50));
  TEST_ASSERT_FALSE(c.fan());
  drain(c, g);
  TEST_ASSERT_EQUAL_STRING("estop", g[0].reason);
  TEST_ASSERT_EQUAL_STRING("หยุดฉุกเฉิน", c.mode(sec(702)));
}

void test_sensors_lost_fan_off_pump_still_waters() {
  Control c;
  c.step(0, at(10, 0), ok(40, 50));
  TEST_ASSERT_TRUE(c.fan());
  c.step(sec(10), at(10, 0), kLost);
  TEST_ASSERT_FALSE(c.fan());
  TEST_ASSERT_TRUE(hasAlert(c, "sensor_lost"));
  c.step(sec(20), at(16, 0), kLost);
  TEST_ASSERT_TRUE(c.pump());  // รดตามเวลาต่อ
}

void test_skipped_watering_alert() {
  Control c;
  c.setEstop(true);
  c.step(0, at(7, 0), ok(30, 50));
  TEST_ASSERT_TRUE(hasAlert(c, "watering_skipped"));
  TEST_ASSERT_FALSE(c.pump());
}

void test_reboot_during_rest_rests_again() {
  Control c;
  c.restoreRest(sec(5));
  TEST_ASSERT_TRUE(c.resting(sec(6)));
  c.step(sec(6), at(10, 0), ok(30, 20));
  TEST_ASSERT_FALSE(c.pump());
}

void test_runs_past_32bit_millis() {
  Control c;
  uint64_t t = 5ULL * 24 * 3600 * 1000;  // 5 วัน เกินช่วง 32 บิต
  c.step(t, at(10, 0), ok(30, 20));
  TEST_ASSERT_TRUE(c.pump());
  c.step(t + sec(601), at(10, 10), ok(30, 20));
  TEST_ASSERT_FALSE(c.pump());
}

void test_fan_rests_before_restarting() {
  Control c;  // ค่าเริ่มต้นพัก 60 วินาที
  c.step(0, at(10, 0), ok(37, 50));
  TEST_ASSERT_TRUE(c.fan());  // เปิดเครื่องแล้วยังไม่เคยปิด ไม่ต้องพัก
  c.step(sec(10), at(10, 0), ok(32, 50));
  TEST_ASSERT_FALSE(c.fan());
  c.step(sec(11), at(10, 0), ok(37, 50));
  TEST_ASSERT_FALSE(c.fan());
  TEST_ASSERT_EQUAL(59, c.fanWaitSeconds(sec(11)));
  c.step(sec(12), at(10, 0), ok(34, 50));  // อุณหภูมิลงมาช่วงกลางระหว่างรอ ยังจำว่าต้องเปิด
  c.setManual(kFan, true, 0);              // คำสั่งผู้ใช้ก็ต้องรอ
  c.step(sec(69), at(10, 1), ok(34, 50));
  TEST_ASSERT_FALSE(c.fan());
  c.clearManual(kFan);
  c.step(sec(69.5), at(10, 1), ok(37, 50));
  c.step(sec(70), at(10, 1), ok(34, 50));
  TEST_ASSERT_TRUE(c.fan());

  Config off = defaultConfig();
  off.fanRestSeconds = 0;
  Control d(off);
  d.step(0, at(10, 0), ok(37, 50));
  d.step(sec(1), at(10, 0), ok(32, 50));
  d.step(sec(2), at(10, 0), ok(37, 50));
  TEST_ASSERT_TRUE(d.fan());
}

static Config cycleConfig() {
  Config c = defaultConfig();
  c.fanMaxRunMinutes = 10;
  c.fanCutRestMinutes = 2;
  c.fanRestSeconds = 0;
  return c;
}

// ครบเวลาแล้วปิด พักครบแล้วเปิดเอง ทั้งตอนร้อนเกินค่าเปิดและตอนอยู่ช่วงกลาง
void test_fan_cuts_after_max_run_and_resumes() {
  const float temps[] = {38, 34};
  for (float temp : temps) {
    Control c(cycleConfig());
    Got g[8];
    c.step(0, at(10, 0), ok(37, 50));
    c.step(sec(599), at(10, 9), ok(temp, 50));
    TEST_ASSERT_TRUE(c.fan());
    drain(c, g);
    c.step(sec(600), at(10, 10), ok(temp, 50));
    TEST_ASSERT_FALSE(c.fan());
    TEST_ASSERT_EQUAL(1, drain(c, g));
    TEST_ASSERT_EQUAL_STRING("fan_cutoff", g[0].reason);
    TEST_ASSERT_EQUAL_STRING("10", g[0].detail);
    Alert a[kMaxAlerts];
    TEST_ASSERT_EQUAL(0, c.takeAlerts(a, kMaxAlerts));  // เป็นการทำงานปกติ ไม่เตือน
    TEST_ASSERT_EQUAL(120, c.fanWaitSeconds(sec(600)));
    c.step(sec(719), at(10, 11), ok(temp, 50));
    TEST_ASSERT_FALSE(c.fan());
    c.step(sec(720), at(10, 12), ok(temp, 50));
    TEST_ASSERT_TRUE(c.fan());
  }
}

void test_fan_cut_rest_uses_the_longer_time() {
  Config cfg = cycleConfig();
  cfg.fanRestSeconds = 300;  // ยาวกว่าพัก 2 นาที
  Control c(cfg);
  c.step(0, at(10, 0), ok(37, 50));
  c.step(sec(600), at(10, 10), ok(37, 50));
  TEST_ASSERT_EQUAL(300, c.fanWaitSeconds(sec(600)));
  // ปิดธรรมดาครั้งถัดไปกลับมาใช้พักทั่วไป
  cfg.fanRestSeconds = 30;
  Control d(cfg);
  d.step(0, at(10, 0), ok(37, 50));
  d.step(sec(600), at(10, 10), ok(37, 50));
  d.step(sec(720), at(10, 12), ok(37, 50));
  d.step(sec(721), at(10, 12), ok(30, 50));
  TEST_ASSERT_EQUAL(30, d.fanWaitSeconds(sec(721)));
}

void test_fan_cut_applies_to_manual_and_zero_means_unlimited() {
  Control c(cycleConfig());
  c.step(0, at(10, 0), ok(30, 50));
  c.setManual(kFan, true, sec(10000));
  c.step(sec(1), at(10, 0), ok(30, 50));
  c.step(sec(601), at(10, 10), ok(30, 50));
  TEST_ASSERT_FALSE(c.fan());
  TEST_ASSERT_FALSE(c.hasManual(kFan));  // ล้างคำสั่งเปิดเอง
  c.step(sec(721), at(10, 12), ok(30, 50));
  TEST_ASSERT_FALSE(c.fan());  // อากาศไม่ร้อน ไม่เปิดเอง

  Config unlimited = cycleConfig();
  unlimited.fanMaxRunMinutes = 0;
  Control d(unlimited);
  d.step(0, at(10, 0), ok(37, 50));
  d.step(sec(24 * 3600), at(10, 0, 1), ok(37, 50));
  TEST_ASSERT_TRUE(d.fan());
}

void test_fan_estop_during_cut_rest_does_not_shorten_it() {
  Control c(cycleConfig());
  Got g[8];
  c.step(0, at(10, 0), ok(37, 50));
  c.step(sec(600), at(10, 10), ok(37, 50));
  c.setEstop(true);
  c.step(sec(610), at(10, 10), ok(37, 50));
  c.setEstop(false);
  c.step(sec(620), at(10, 10), ok(37, 50));
  TEST_ASSERT_FALSE(c.fan());
  c.step(sec(720), at(10, 12), ok(37, 50));
  TEST_ASSERT_TRUE(c.fan());

  Control d(cycleConfig());  // ครบเวลาพร้อมหยุดฉุกเฉิน: เหตุผลต้องเป็น estop
  d.step(0, at(10, 0), ok(37, 50));
  drain(d, g);
  d.setEstop(true);
  d.step(sec(600), at(10, 10), ok(37, 50));
  drain(d, g);
  TEST_ASSERT_EQUAL_STRING("estop", g[0].reason);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_defaults_are_valid);
  RUN_TEST(test_fan_hysteresis_and_events);
  RUN_TEST(test_pump_schedule_vs_humidity);
  RUN_TEST(test_schedule_starts_once_per_minute);
  RUN_TEST(test_watering_length_change_applies_to_current_round);
  RUN_TEST(test_no_schedule_without_clock);
  RUN_TEST(test_cutoff_then_rest);
  RUN_TEST(test_cutoff_with_zero_rest_stops_one_round);
  RUN_TEST(test_manual_expires_and_estop_overrides);
  RUN_TEST(test_sensors_lost_fan_off_pump_still_waters);
  RUN_TEST(test_skipped_watering_alert);
  RUN_TEST(test_reboot_during_rest_rests_again);
  RUN_TEST(test_runs_past_32bit_millis);
  RUN_TEST(test_fan_rests_before_restarting);
  RUN_TEST(test_fan_cuts_after_max_run_and_resumes);
  RUN_TEST(test_fan_cut_rest_uses_the_longer_time);
  RUN_TEST(test_fan_cut_applies_to_manual_and_zero_means_unlimited);
  RUN_TEST(test_fan_estop_during_cut_rest_does_not_shorten_it);
  return UNITY_END();
}
