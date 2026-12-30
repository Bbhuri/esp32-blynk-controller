#include <unity.h>

#include <ArduinoJson.h>
#include <string.h>

#include <string>
#include <vector>

#include "cabinet.h"

using namespace gl;

struct Fake : Transport {
  struct Msg { std::string topic, payload; };
  std::vector<Msg> sent;
  bool connected() override { return true; }
  void publish(const char* topic, const std::string& payload, bool) override { sent.push_back({topic, payload}); }
  int count(const char* topic) { int n = 0; for (auto& m : sent) n += m.topic == topic; return n; }
  Msg* last(const char* topic) { Msg* r = nullptr; for (auto& m : sent) if (m.topic == topic) r = &m; return r; }
};

static const int64_t kEpoch = 1800000000;

void test_newer_config_applies_older_is_ignored() {
  Fake t; Cabinet c(&t);
  c.onMessage("config", R"({"fan_on_temp":38,"updated_at_ms":2000})", 0, kEpoch, 420);
  TEST_ASSERT_EQUAL_FLOAT(38, c.control().config().fanOnTempC);
  c.onMessage("config", R"({"fan_on_temp":39,"updated_at_ms":1000})", 0, kEpoch, 420);
  TEST_ASSERT_EQUAL_FLOAT(38, c.control().config().fanOnTempC);  // เก่ากว่า ถูกทิ้ง
  c.onMessage("server", R"({"online":true})", 0, kEpoch, 420);
  TEST_ASSERT_EQUAL(1, t.count("config_state"));  // บอกเซิร์ฟเวอร์ให้ใช้ค่าของตู้
}

void test_invalid_config_is_rejected() {
  Fake t; Cabinet c(&t);
  c.onMessage("config", R"({"fan_on_temp":30,"fan_off_temp":35,"updated_at_ms":5})", 0, kEpoch, 420);
  TEST_ASSERT_EQUAL_FLOAT(36, c.control().config().fanOnTempC);
}

void test_local_edit_is_sent_once_server_online() {
  Fake t; Cabinet c(&t);
  Config cfg = defaultConfig();
  cfg.fanOnTempC = 37;
  TEST_ASSERT_TRUE(c.setLocalConfig(cfg, kEpoch));
  TEST_ASSERT_EQUAL(0, t.count("config_state"));  // เซิร์ฟเวอร์ยังไม่ออนไลน์ รอไว้
  c.onMessage("server", R"({"online":true})", 0, kEpoch, 420);
  TEST_ASSERT_EQUAL(1, t.count("config_state"));
  JsonDocument d;
  deserializeJson(d, t.last("config_state")->payload);
  TEST_ASSERT_EQUAL_FLOAT(37, d["fan_on_temp"].as<float>());
  TEST_ASSERT_EQUAL_UINT64((uint64_t)kEpoch * 1000, d["updated_at_ms"].as<uint64_t>());
  TEST_ASSERT_EQUAL_STRING("07:00", d["water_times"][0]);
  Config bad = cfg; bad.fanOffTempC = 50;
  TEST_ASSERT_FALSE(c.setLocalConfig(bad, kEpoch));
}

void test_local_edit_without_clock_still_applies() {
  Fake t; Cabinet c(&t);
  c.onMessage("config", R"({"fan_on_temp":38,"updated_at_ms":5000})", 0, 0, 420);
  Config cfg = c.control().config(); cfg.fanOnTempC = 39;
  TEST_ASSERT_TRUE(c.setLocalConfig(cfg, 0));
  TEST_ASSERT_EQUAL_FLOAT(39, c.control().config().fanOnTempC);
  TEST_ASSERT_EQUAL_UINT64(5001, c.control().config().updatedAtMs);
}

static SensorSample good(float temp, float hum) { return {1, true, temp, hum}; }
static const SensorSample kBad = {1, false, 0, 0};

void test_state_heartbeat_is_faster_than_server_timeout() {
  Fake t; Cabinet c(&t);  // รอบอ่านเซนเซอร์ค่าเริ่มต้น 10 วินาที
  SensorSample s = good(30, 50);
  c.tick(0, kEpoch, 420, &s, 1);
  for (uint64_t ms = 500; ms <= 10000; ms += 500) c.run(ms, kEpoch + ms / 1000, 420);
  TEST_ASSERT_EQUAL(4, t.count("state"));  // ตอนอ่าน + วินาทีที่ 3, 6, 9
}

void test_nothing_is_decided_before_the_first_reading() {
  Fake t; Cabinet c(&t);
  c.onMessage("server", R"({"online":true})", 0, kEpoch, 420);
  c.run(5000, kEpoch, 420);
  TEST_ASSERT_EQUAL(0, t.count("state"));
  TEST_ASSERT_EQUAL(0, t.count("alert"));
}

void test_rules_run_between_sensor_readings() {
  Fake t; Cabinet c(&t);
  SensorSample s = good(30, 20);
  c.tick(0, kEpoch, 420, &s, 1);
  TEST_ASSERT_TRUE(c.control().pump());
  c.run(600000, kEpoch + 600, 420);  // ครบเวลาสูงสุดระหว่างรอบอ่าน ต้องตัดทันที
  TEST_ASSERT_FALSE(c.control().pump());
}

void test_timing_settings_come_from_config() {
  Fake t; Cabinet c(&t);
  c.onMessage("config", R"({"check_seconds":20,"record_seconds":30,"manual_minutes":2,"lost_rounds":1,"updated_at_ms":9})", 0, kEpoch, 420);
  TEST_ASSERT_EQUAL(20, c.control().config().checkSeconds);
  c.onMessage("server", R"({"online":true})", 0, kEpoch, 420);
  SensorSample s = good(30, 50);
  c.tick(0, kEpoch, 420, &s, 1);
  c.tick(20000, kEpoch + 20, 420, &s, 1);
  TEST_ASSERT_EQUAL(1, t.count("telemetry"));  // ยังไม่ครบ 30 วินาที
  c.tick(40000, kEpoch + 40, 420, &s, 1);
  TEST_ASSERT_EQUAL(2, t.count("telemetry"));
  c.onMessage("command", R"({"command_id":"m1","actuator":"fan","action":"on","expires_at":1800000100})", 40000, kEpoch, 420);
  c.run(40000 + 119000, kEpoch + 159, 420);
  TEST_ASSERT_TRUE(c.control().hasManual(kFan));
  c.run(40000 + 121000, kEpoch + 161, 420);
  TEST_ASSERT_FALSE(c.control().hasManual(kFan));  // หมดอายุตาม manual_minutes
  SensorSample bad = kBad;
  c.tick(180000, kEpoch + 180, 420, &bad, 1);
  TEST_ASSERT_TRUE(c.control().sensorsLost());  // lost_rounds = 1
}

void test_bad_timing_settings_are_rejected() {
  Fake t; Cabinet c(&t);
  c.onMessage("config", R"({"check_seconds":30,"record_seconds":10,"updated_at_ms":9})", 0, kEpoch, 420);
  TEST_ASSERT_EQUAL(10, c.control().config().checkSeconds);
}

void test_command_flow_and_dedupe() {
  Fake t; Cabinet c(&t);
  const char* cmd = R"({"command_id":"a1","actuator":"fan","action":"on","duration_s":60,"expires_at":1800000100})";
  c.onMessage("command", cmd, 0, kEpoch, 420);
  TEST_ASSERT_TRUE(c.control().hasManual(kFan));
  c.onMessage("command", cmd, 0, kEpoch, 420);
  TEST_ASSERT_EQUAL(2, t.count("ack"));
  TEST_ASSERT_NOT_NULL(strstr(t.last("ack")->payload.c_str(), "รหัสคำสั่งซ้ำ"));
  c.onMessage("command", R"({"command_id":"a2","actuator":"fan","action":"on","expires_at":1})", 0, kEpoch, 420);
  TEST_ASSERT_NOT_NULL(strstr(t.last("ack")->payload.c_str(), "หมดอายุ"));
  c.onMessage("command", R"({"command_id":"a3","actuator":"fan","action":"on","expires_at":1800000100})", 0, 0, 420);
  TEST_ASSERT_NOT_NULL(strstr(t.last("ack")->payload.c_str(), "ยังไม่ได้ตั้งเวลา"));
}

void test_fan_on_is_refused_while_resting() {
  Fake t; Cabinet c(&t);
  SensorSample s = good(30, 50);
  c.tick(0, kEpoch, 420, &s, 1);
  c.onMessage("command", R"({"command_id":"f1","actuator":"fan","action":"on","expires_at":1800000100})", 1000, kEpoch, 420);
  c.onMessage("command", R"({"command_id":"f2","actuator":"fan","action":"off","expires_at":1800000100})", 2000, kEpoch, 420);
  c.onMessage("command", R"({"command_id":"f3","actuator":"fan","action":"on","expires_at":1800000100})", 3000, kEpoch, 420);
  TEST_ASSERT_NOT_NULL(strstr(t.last("ack")->payload.c_str(), "รออีก 59 วินาที"));
  c.run(6000, kEpoch, 420);
  JsonDocument d;
  deserializeJson(d, t.last("state")->payload);
  TEST_ASSERT_EQUAL(56, d["fan_wait_seconds"].as<int>());
  TEST_ASSERT_FALSE(d["fan"].as<bool>());
}

void test_manual_off_stays_off_until_released() {
  Fake t; Cabinet c(&t);
  SensorSample hot = good(40, 20);
  c.tick(0, kEpoch, 420, &hot, 1);
  c.onMessage("command", R"({"command_id":"h1","actuator":"fan","action":"off","duration_s":60,"expires_at":1800000100})", 1000, kEpoch, 420);
  c.onMessage("command", R"({"command_id":"h2","actuator":"pump","action":"off","expires_at":1800000100})", 1000, kEpoch, 420);
  c.tick(24ULL * 3600 * 1000, kEpoch + 86400, 420, &hot, 1);  // หนึ่งวันผ่านไปก็ยังปิด
  TEST_ASSERT_FALSE(c.control().fan());
  TEST_ASSERT_FALSE(c.control().pump());
  TEST_ASSERT_TRUE(c.control().heldOff(kFan));
  c.onMessage("command", R"({"command_id":"h3","actuator":"fan","action":"auto","expires_at":1800090000})", 24ULL * 3600 * 1000 + 1, kEpoch + 86400, 420);
  TEST_ASSERT_TRUE(c.control().fan());
}

void test_fan_cycle_settings_and_refusal_message() {
  Fake t; Cabinet c(&t);
  c.onMessage("config", R"({"fan_max_run_minutes":1,"fan_cut_rest_minutes":5,"updated_at_ms":9})", 0, kEpoch, 420);
  TEST_ASSERT_EQUAL_FLOAT(1, c.control().config().fanMaxRunMinutes);
  c.onMessage("config", R"({"fan_cut_rest_minutes":0,"updated_at_ms":10})", 0, kEpoch, 420);
  TEST_ASSERT_EQUAL_FLOAT(5, c.control().config().fanCutRestMinutes);  // 0 ไม่รับ
  SensorSample s = good(38, 50);
  c.tick(0, kEpoch, 420, &s, 1);
  c.run(60000, kEpoch + 60, 420);
  TEST_ASSERT_FALSE(c.control().fan());
  c.onMessage("command", R"({"command_id":"r1","actuator":"fan","action":"on","expires_at":1800000100})", 61000, kEpoch + 61, 420);
  TEST_ASSERT_NOT_NULL(strstr(t.last("ack")->payload.c_str(), "พัดลมอยู่ในช่วงพัก รออีก 5 นาที"));
  c.onMessage("server", R"({"online":true})", 61000, kEpoch + 61, 420);
  c.onMessage("config", R"({"fan_on_temp":99,"updated_at_ms":1})", 61000, kEpoch + 61, 420);  // เก่ากว่า
  c.run(62000, kEpoch + 62, 420);
  JsonDocument d;
  deserializeJson(d, t.last("config_state")->payload);
  TEST_ASSERT_EQUAL_FLOAT(1, d["fan_max_run_minutes"].as<float>());
  TEST_ASSERT_EQUAL_FLOAT(5, d["fan_cut_rest_minutes"].as<float>());
}

// B1: นาฬิกาตู้เร็วกว่าเซิร์ฟเวอร์ หยุดฉุกเฉินต้องยังทำงาน
void test_estop_on_ignores_expiry_but_off_does_not() {
  Fake t; Cabinet c(&t);
  c.onMessage("command", R"({"command_id":"e1","actuator":"estop","action":"on","expires_at":1800000000})", 0, kEpoch + 31, 420);
  TEST_ASSERT_TRUE(c.control().estop());
  c.onMessage("command", R"({"command_id":"e2","actuator":"estop","action":"off","expires_at":1800000000})", 0, kEpoch + 31, 420);
  TEST_ASSERT_TRUE(c.control().estop());
  TEST_ASSERT_NOT_NULL(strstr(t.last("ack")->payload.c_str(), "หมดอายุ"));
}

// B2/B3: ค่าที่อ่านก่อนได้เวลา รอไว้แล้วคำนวณเวลาย้อนหลัง ส่วนแจ้งเตือน/เหตุการณ์ส่งเลย
void test_readings_before_clock_are_backdated() {
  Fake t; Cabinet c(&t);
  c.onMessage("server", R"({"online":true})", 0, 0, 420);
  SensorSample s = good(38, 50);
  c.tick(0, 0, 420, &s, 1);
  TEST_ASSERT_EQUAL(0, t.count("telemetry"));  // ยังไม่มีเวลา ห้ามส่งปี 1970
  TEST_ASSERT_EQUAL(1, t.count("event"));      // เหตุการณ์ไม่ต้องรอ แม้อยู่หลังค่าที่รอในคิว
  TEST_ASSERT_NOT_NULL(strstr(t.last("event")->payload.c_str(), "\"time\":\"\""));
  c.tick(60000, 0, 420, &s, 1);
  c.run(90000, kEpoch, 420);  // ได้เวลาแล้ว
  TEST_ASSERT_EQUAL(2, t.count("telemetry"));
  std::vector<std::string> times;
  std::vector<uint32_t> seqs;
  for (auto& m : t.sent) if (m.topic == "telemetry") {
    JsonDocument d;
    deserializeJson(d, m.payload);
    times.push_back(d["read_at"].as<const char*>());
    seqs.push_back(d["seq"].as<uint32_t>());
  }
  TEST_ASSERT_EQUAL_STRING("2027-01-15T14:58:30+07:00", times[0].c_str());  // 90 วินาทีก่อนได้เวลา
  TEST_ASSERT_EQUAL_STRING("2027-01-15T14:59:30+07:00", times[1].c_str());
  TEST_ASSERT_TRUE(seqs[0] >= kEpoch - 90);  // เริ่มจาก epoch เสมอ ไม่ใช่ 1
  TEST_ASSERT_TRUE(seqs[1] > seqs[0]);

  Fake t2; Cabinet reboot(&t2);  // บูตครั้งถัดไป เลขต้องไม่ชนของเดิม
  reboot.onMessage("server", R"({"online":true})", 0, 0, 420);
  reboot.tick(0, 0, 420, &s, 1);
  reboot.run(5000, kEpoch + 600, 420);
  JsonDocument d;
  deserializeJson(d, t2.last("telemetry")->payload);
  TEST_ASSERT_TRUE(d["seq"].as<uint32_t>() > seqs[1]);
}

// B4: ข้อความภาษาไทยต้องไม่ขาด
void test_thai_alert_messages_are_whole() {
  Fake t; Cabinet c(&t);
  c.onMessage("config", R"({"lost_rounds":1,"updated_at_ms":9})", 0, kEpoch, 420);
  c.onMessage("server", R"({"online":true})", 0, kEpoch, 420);
  SensorSample bad = kBad;
  c.tick(0, kEpoch, 420, &bad, 1);
  JsonDocument d;
  deserializeJson(d, t.last("alert")->payload);
  TEST_ASSERT_EQUAL_STRING("ไม่มีข้อมูลเซนเซอร์ ปิดพัดลม ปั๊มรดตามเวลาเท่านั้น", d["message"].as<const char*>());
}

void test_one_bad_sensor_is_reported_once() {
  Fake t; Cabinet c(&t);
  c.onMessage("server", R"({"online":true})", 0, kEpoch, 420);
  SensorSample s[3] = {{1, true, 30, 50}, {2, false, 0, 0}, {3, true, 30, 50}};  // ตัวที่ 2 ไม่เคยตอบตั้งแต่บูต
  c.tick(0, kEpoch, 420, s, 3);
  c.tick(10000, kEpoch + 10, 420, s, 3);
  TEST_ASSERT_EQUAL(0, t.count("alert"));  // ยังไม่ครบ lost_rounds = 3
  for (int i = 2; i < 6; i++) c.tick(i * 10000, kEpoch + i * 10, 420, s, 3);
  TEST_ASSERT_EQUAL(1, t.count("alert"));
  JsonDocument d;
  deserializeJson(d, t.last("alert")->payload);
  TEST_ASSERT_EQUAL_STRING("sensor_fault", d["type"].as<const char*>());
  TEST_ASSERT_NOT_NULL(strstr(d["message"].as<const char*>(), "ตัวที่ 2"));
  s[1] = {2, true, 30, 50};
  c.tick(60000, kEpoch + 60, 420, s, 3);
  s[1].ok = false;
  for (int i = 7; i < 10; i++) c.tick(i * 10000, kEpoch + i * 10, 420, s, 3);
  TEST_ASSERT_EQUAL(2, t.count("alert"));  // กลับมาแล้วเสียใหม่ แจ้งอีกครั้ง
}

void test_all_sensors_bad_is_only_sensor_lost() {
  Fake t; Cabinet c(&t);
  c.onMessage("server", R"({"online":true})", 0, kEpoch, 420);
  SensorSample s[3] = {{1, false, 0, 0}, {2, false, 0, 0}, {3, false, 0, 0}};
  for (int i = 0; i < 6; i++) c.tick(i * 10000, kEpoch + i * 10, 420, s, 3);
  TEST_ASSERT_EQUAL(1, t.count("alert"));
  TEST_ASSERT_NOT_NULL(strstr(t.last("alert")->payload.c_str(), "sensor_lost"));
}

void test_panel_manual_works_without_clock_or_server() {
  Fake t; Cabinet c(&t);
  SensorSample s = good(30, 50);  // เย็นและชื้นพอ: อัตโนมัติปิดทั้งคู่
  c.tick(0, 0, 420, &s, 1);
  TEST_ASSERT_TRUE(c.manual(kFan, ManualAction::On, 300, 1000, 0, 420) == ManualResult::Done);
  TEST_ASSERT_TRUE(c.manual(kPump, ManualAction::On, 300, 1000, 0, 420) == ManualResult::Done);
  TEST_ASSERT_TRUE(c.control().fan() && c.control().pump());  // มีผลทันที
  c.run(301000, 0, 420);
  TEST_ASSERT_FALSE(c.control().fan() || c.control().pump());  // ครบเวลาแล้วกลับเป็นอัตโนมัติ
  TEST_ASSERT_FALSE(c.control().hasManual(kFan));
}

void test_panel_manual_follows_safety_rules() {
  Fake t; Cabinet c(&t);
  Config cfg = defaultConfig(); cfg.maxRunMinutes = 1;
  c.setLocalConfig(cfg, 0);
  SensorSample s = good(30, 50);
  c.tick(0, 0, 420, &s, 1);
  c.manual(kFan, ManualAction::On, 300, 1000, 0, 420);
  c.manual(kFan, ManualAction::Off, 0, 2000, 0, 420);
  TEST_ASSERT_TRUE(c.control().heldOff(kFan));
  TEST_ASSERT_TRUE(c.manual(kFan, ManualAction::On, 300, 3000, 0, 420) == ManualResult::FanResting);
  TEST_ASSERT_TRUE(c.manual(kFan, ManualAction::Auto, 0, 3000, 0, 420) == ManualResult::Done);
  TEST_ASSERT_FALSE(c.control().hasManual(kFan));
  c.manual(kPump, ManualAction::On, 300, 3000, 0, 420);
  c.run(63000, 0, 420);  // ปั๊มครบเวลาสูงสุด ถูกตัดแม้ผู้ใช้สั่งเปิด
  TEST_ASSERT_FALSE(c.control().pump());
  TEST_ASSERT_TRUE(c.manual(kPump, ManualAction::On, 300, 64000, 0, 420) == ManualResult::PumpResting);
  c.control().setEstop(true);
  TEST_ASSERT_TRUE(c.manual(kFan, ManualAction::On, 300, 900000, 0, 420) == ManualResult::Estop);
  TEST_ASSERT_FALSE(c.control().fan());
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_newer_config_applies_older_is_ignored);
  RUN_TEST(test_invalid_config_is_rejected);
  RUN_TEST(test_local_edit_is_sent_once_server_online);
  RUN_TEST(test_local_edit_without_clock_still_applies);
  RUN_TEST(test_state_heartbeat_is_faster_than_server_timeout);
  RUN_TEST(test_nothing_is_decided_before_the_first_reading);
  RUN_TEST(test_rules_run_between_sensor_readings);
  RUN_TEST(test_timing_settings_come_from_config);
  RUN_TEST(test_bad_timing_settings_are_rejected);
  RUN_TEST(test_command_flow_and_dedupe);
  RUN_TEST(test_fan_on_is_refused_while_resting);
  RUN_TEST(test_manual_off_stays_off_until_released);
  RUN_TEST(test_fan_cycle_settings_and_refusal_message);
  RUN_TEST(test_estop_on_ignores_expiry_but_off_does_not);
  RUN_TEST(test_readings_before_clock_are_backdated);
  RUN_TEST(test_thai_alert_messages_are_whole);
  RUN_TEST(test_one_bad_sensor_is_reported_once);
  RUN_TEST(test_all_sensors_bad_is_only_sensor_lost);
  RUN_TEST(test_panel_manual_works_without_clock_or_server);
  RUN_TEST(test_panel_manual_follows_safety_rules);
  return UNITY_END();
}
