// ตู้เสมือน: ใช้ gl::Cabinet ชุดเดียวกับที่จะลงบอร์ด รันบน Mac แทนตัวจำลอง Python
// คุยกับ demo/simulator/vcab_bridge.py ผ่าน stdin/stdout บรรทัดละข้อความ
//   เข้า:  <topic>\t<payload>            (topic คือส่วนหลัง gl/gh1/)
//   ออก:   <topic>\t<retain 0|1>\t<payload>
// สภาพอากาศจำลอง (temp, hum, sensor_fail) มาทางหัวข้อ sim เหมือนตัวจำลองเดิม
#include <ArduinoJson.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

#include <string>

#include "cabinet.h"

using namespace gl;

namespace {

uint64_t nowMs() {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (uint64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

struct StdoutTransport : Transport {
  bool connected() override { return true; }
  void publish(const char* topic, const std::string& payload, bool retain) override {
    printf("%s\t%d\t%s\n", topic, retain ? 1 : 0, payload.c_str());
    fflush(stdout);
  }
};

struct Weather {
  float temp = 32.0f;
  float hum = 55.0f;
  bool fail = false;
  int failAddr = 0;     // เซนเซอร์ตัวที่จำลองว่าเสีย (0 = ไม่มี)
  int clockOffset = 0;  // นาฬิกาตู้เร็ว(+)/ช้า(-) กี่วินาที
  bool noClock = false; // จำลองตู้ที่ยังไม่ได้เวลา
} weather;

// เวลาที่ตู้เห็น (0 = ยังไม่ได้ตั้งเวลา)
int64_t cabinetEpoch() { return weather.noClock ? 0 : (int64_t)time(nullptr) + weather.clockOffset; }

float jitter(float span) { return ((float)rand() / (float)RAND_MAX * 2.0f - 1.0f) * span; }

std::string weatherJson() {
  JsonDocument d;
  d["temp"] = weather.temp; d["hum"] = weather.hum; d["sensor_fail"] = weather.fail;
  d["sensor_fail_addr"] = weather.failAddr; d["clock_offset_s"] = weather.clockOffset; d["no_clock"] = weather.noClock;
  std::string out; serializeJson(d, out); return out;
}

int tzOffsetMin(time_t t) {
  struct tm local;
  localtime_r(&t, &local);
  return (int)(local.tm_gmtoff / 60);
}

}  // namespace

int main() {
  StdoutTransport transport;
  // demo ใช้รอบสั้นกว่าของจริง (อ่าน 2 วินาที บันทึก 5 วินาที) เซิร์ฟเวอร์ส่งค่าตั้งมาทับได้
  Config config = defaultConfig();
  config.checkSeconds = getenv("DEFAULT_CHECK_SECONDS") ? atoi(getenv("DEFAULT_CHECK_SECONDS")) : 2;
  config.recordSeconds = getenv("DEFAULT_RECORD_SECONDS") ? atoi(getenv("DEFAULT_RECORD_SECONDS")) : 5;
  config.fanRestSeconds = getenv("DEFAULT_FAN_REST_SECONDS") ? atoi(getenv("DEFAULT_FAN_REST_SECONDS")) : 5;
  srand((unsigned)time(nullptr));
  Cabinet cabinet(&transport, 30 * 60 / 5 * 3, config);  // คิว 30 นาทีที่รอบบันทึก 5 วินาที
  cabinet.setSimJson(weatherJson());

  auto sample = [&](SensorSample* out) {
    for (int i = 0; i < 3; i++) {
      float h = weather.hum + jitter(1.0f);
      out[i] = {(uint8_t)(i + 1), !weather.fail && weather.failAddr != i + 1, roundf((weather.temp + jitter(0.3f)) * 10) / 10,
                roundf((h < 0 ? 0 : h > 100 ? 100 : h) * 10) / 10};
    }
  };
  auto tick = [&]() {
    SensorSample s[3];
    sample(s);
    time_t t = time(nullptr);
    cabinet.tick(nowMs(), cabinetEpoch(), tzOffsetMin(t), s, 3);
  };

  uint64_t lastRead = 0;
  bool hasRead = false;
  std::string buffer;
  while (true) {
    uint64_t now = nowMs();
    if (!hasRead || now - lastRead >= cabinet.control().config().checkSeconds * 1000ULL) {
      hasRead = true;
      lastRead = now;
      tick();
    } else {
      time_t t = time(nullptr);
      cabinet.run(now, cabinetEpoch(), tzOffsetMin(t));
    }
    struct pollfd pfd = {STDIN_FILENO, POLLIN, 0};
    if (poll(&pfd, 1, 500) > 0) {
      char chunk[4096];
      ssize_t n = read(STDIN_FILENO, chunk, sizeof(chunk));
      if (n <= 0) return 0;  // bridge ปิด -> ตู้ดับ
      buffer.append(chunk, n);
      size_t eol;
      while ((eol = buffer.find('\n')) != std::string::npos) {
        std::string line = buffer.substr(0, eol);
        buffer.erase(0, eol + 1);
        size_t tab = line.find('\t');
        if (tab == std::string::npos) continue;
        std::string topic = line.substr(0, tab), payload = line.substr(tab + 1);
        time_t t = time(nullptr);
        if (topic == "sim") {
          JsonDocument d;
          if (!deserializeJson(d, payload)) {
            if (d["temp"].is<float>()) weather.temp = d["temp"];
            if (d["hum"].is<float>()) weather.hum = d["hum"];
            if (d["sensor_fail"].is<bool>()) weather.fail = d["sensor_fail"];
            if (d["sensor_fail_addr"].is<int>()) weather.failAddr = d["sensor_fail_addr"];
            if (d["clock_offset_s"].is<int>()) weather.clockOffset = d["clock_offset_s"];
            if (d["no_clock"].is<bool>()) weather.noClock = d["no_clock"];
            cabinet.setSimJson(weatherJson());
            tick();
          }
        } else {
          cabinet.onMessage(topic, payload, nowMs(), cabinetEpoch(), tzOffsetMin(t));
        }
      }
    }
  }
}
