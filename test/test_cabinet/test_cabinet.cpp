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

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_newer_config_applies_older_is_ignored);
  RUN_TEST(test_invalid_config_is_rejected);
  RUN_TEST(test_local_edit_is_sent_once_server_online);
  RUN_TEST(test_local_edit_without_clock_still_applies);
  RUN_TEST(test_command_flow_and_dedupe);
  return UNITY_END();
}
