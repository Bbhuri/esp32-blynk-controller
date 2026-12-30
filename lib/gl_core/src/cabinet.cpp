#include "cabinet.h"

#include <ArduinoJson.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include <algorithm>

namespace gl {

namespace {
float medianOf(float* v, int n) {
  std::sort(v, v + n);
  return (n % 2) ? v[n / 2] : (v[n / 2 - 1] + v[n / 2]) / 2.0f;
}
float round1(float x) { return roundf(x * 10.0f) / 10.0f; }
}  // namespace

Cabinet::Cabinet(Transport* transport, size_t outboxMax, const Config& config)
    : transport_(transport), outboxMax_(outboxMax), control_(config) {
  last_ = {true, NAN, NAN};
}

std::string Cabinet::isoTime(int64_t epochSec, int tz) {
  time_t t = (time_t)(epochSec + tz * 60);
  struct tm parts;
  gmtime_r(&t, &parts);
  char text[40];
  int a = tz < 0 ? -tz : tz;
  snprintf(text, sizeof(text), "%04d-%02d-%02dT%02d:%02d:%02d%c%02d:%02d", parts.tm_year + 1900, parts.tm_mon + 1,
           parts.tm_mday, parts.tm_hour, parts.tm_min, parts.tm_sec, tz < 0 ? '-' : '+', a / 60, a % 60);
  return text;
}

void Cabinet::queue(const char* topic, const std::string& payload) {
  if (outbox_.size() >= outboxMax_) outbox_.pop_front();  // เต็ม: ทิ้งของเก่าสุด
  outbox_.push_back({topic, payload, false, 0});
}

// ได้เวลาแล้ว: คำนวณเวลาย้อนหลังให้ค่าที่รออยู่
void Cabinet::stampWaiting(uint64_t nowMs, int64_t epochSec, int tz) {
  if (epochSec <= 0) return;
  for (Queued& q : outbox_) {
    if (!q.waitingClock) continue;
    int64_t readAt = epochSec - (int64_t)((nowMs - q.atMs) / 1000);
    JsonDocument d;
    deserializeJson(d, q.payload);
    // seq เริ่มจากเวลาจริงเสมอ เลขของการบูตครั้งก่อนจึงไม่ซ้ำ (ซ้ำแล้วเซิร์ฟเวอร์ทิ้ง)
    if (seq_ == 0) seq_ = (uint32_t)readAt;
    d["read_at"] = isoTime(readAt, tz);
    d["seq"] = ++seq_;
    q.payload.clear();
    serializeJson(d, q.payload);
    q.waitingClock = false;
  }
}

void Cabinet::publishConfigState() {
  const Config& c = control_.config();
  JsonDocument d;
  d["fan_on_temp"] = c.fanOnTempC; d["fan_off_temp"] = c.fanOffTempC;
  d["pump_on_hum"] = c.pumpOnHumidityPct; d["pump_off_hum"] = c.pumpOffHumidityPct;
  JsonArray times = d["water_times"].to<JsonArray>();
  for (int i = 0; i < c.waterCount; i++) {
    char text[8];
    snprintf(text, sizeof(text), "%02d:%02d", c.waterTimes[i] / 60, c.waterTimes[i] % 60);
    times.add(text);
  }
  d["water_minutes"] = c.waterMinutes; d["max_run_minutes"] = c.maxRunMinutes; d["rest_minutes"] = c.restMinutes;
  d["check_seconds"] = c.checkSeconds; d["record_seconds"] = c.recordSeconds;
  d["manual_minutes"] = c.manualMinutes; d["lost_rounds"] = c.lostRounds;
  d["fan_rest_seconds"] = c.fanRestSeconds;
  d["fan_max_run_minutes"] = c.fanMaxRunMinutes; d["fan_cut_rest_minutes"] = c.fanCutRestMinutes;
  d["updated_at_ms"] = c.updatedAtMs;
  std::string out;
  serializeJson(d, out);
  transport_->publish("config_state", out, false);
}

bool Cabinet::setLocalConfig(const Config& config, int64_t epochSec) {
  Config c = config;
  normalizeWaterTimes(c);
  if (validate(c) != nullptr) return false;
  // ไม่มีนาฬิกา (ไม่มี Wi-Fi) ก็ยังแก้ที่ตู้ได้ ใช้ตัวนับต่อจากค่าเดิมเป็นเวลาแก้
  uint64_t stamp = epochSec > 0 ? (uint64_t)epochSec * 1000 : 0;
  if (stamp <= control_.config().updatedAtMs) stamp = control_.config().updatedAtMs + 1;  // ต้องใหม่กว่าเดิมเสมอ
  c.updatedAtMs = stamp;
  control_.setConfig(c);
  configDirty_ = true;
  flush();
  return true;
}

void Cabinet::flush() {
  if (configDirty_ && serverOnline_ && transport_->connected()) {
    publishConfigState();
    configDirty_ = false;
  }
  // รายการที่ยังรอเวลาถูกข้ามไป ไม่ให้ขวางแจ้งเตือนและเหตุการณ์ข้างหลัง
  for (auto it = outbox_.begin(); it != outbox_.end() && serverOnline_ && transport_->connected();) {
    if (it->waitingClock) {
      ++it;
      continue;
    }
    transport_->publish(it->topic.c_str(), it->payload, false);
    it = outbox_.erase(it);
  }
}

void Cabinet::ack(const std::string& id, const char* status, const char* reason) {
  JsonDocument doc;
  doc["command_id"] = id;
  doc["status"] = status;
  doc["reason"] = reason;
  std::string out;
  serializeJson(doc, out);
  transport_->publish("ack", out, false);
}

void Cabinet::handleConfig(const std::string& payload) {
  JsonDocument doc;
  if (deserializeJson(doc, payload)) return;
  Config c = control_.config();
  if (doc["fan_on_temp"].is<float>()) c.fanOnTempC = doc["fan_on_temp"];
  if (doc["fan_off_temp"].is<float>()) c.fanOffTempC = doc["fan_off_temp"];
  if (doc["pump_on_hum"].is<float>()) c.pumpOnHumidityPct = doc["pump_on_hum"];
  if (doc["pump_off_hum"].is<float>()) c.pumpOffHumidityPct = doc["pump_off_hum"];
  if (doc["water_minutes"].is<float>()) c.waterMinutes = doc["water_minutes"];
  if (doc["max_run_minutes"].is<float>()) c.maxRunMinutes = doc["max_run_minutes"];
  if (doc["rest_minutes"].is<float>()) c.restMinutes = doc["rest_minutes"];
  if (doc["check_seconds"].is<uint16_t>()) c.checkSeconds = doc["check_seconds"];
  if (doc["record_seconds"].is<uint16_t>()) c.recordSeconds = doc["record_seconds"];
  if (doc["manual_minutes"].is<uint16_t>()) c.manualMinutes = doc["manual_minutes"];
  if (doc["lost_rounds"].is<uint16_t>()) c.lostRounds = doc["lost_rounds"];
  if (doc["fan_rest_seconds"].is<uint16_t>()) c.fanRestSeconds = doc["fan_rest_seconds"];
  if (doc["fan_max_run_minutes"].is<float>()) c.fanMaxRunMinutes = doc["fan_max_run_minutes"];
  if (doc["fan_cut_rest_minutes"].is<float>()) c.fanCutRestMinutes = doc["fan_cut_rest_minutes"];
  if (doc["water_times"].is<JsonArray>()) {
    c.waterCount = 0;
    for (JsonVariant v : doc["water_times"].as<JsonArray>()) {
      int m = parseClock(v | "");
      if (m >= 0 && c.waterCount < kMaxWaterTimes) c.waterTimes[c.waterCount++] = (uint16_t)m;
    }
    normalizeWaterTimes(c);
  }
  // ใครแก้ล่าสุดชนะ: ค่าที่เก่ากว่าของตู้ถูกทิ้ง และบอกเซิร์ฟเวอร์ให้ใช้ค่าของตู้
  uint64_t stamp = doc["updated_at_ms"].is<uint64_t>() ? doc["updated_at_ms"].as<uint64_t>() : control_.config().updatedAtMs;
  if (stamp < control_.config().updatedAtMs) { configDirty_ = true; return; }
  c.updatedAtMs = stamp;
  if (validate(c) == nullptr) control_.setConfig(c);  // ค่าไม่ถูกต้อง: คงค่าเดิม
}

ManualResult Cabinet::manual(Actuator who, ManualAction action, double durationS, uint64_t nowMs, int64_t epochSec,
                             int tz) {
  if (control_.estop()) return ManualResult::Estop;
  bool on = action == ManualAction::On;
  if (on && who == kPump && control_.resting(nowMs)) return ManualResult::PumpResting;
  if (on && who == kFan && control_.fanWaitSeconds(nowMs) > 0) return ManualResult::FanResting;
  if (action == ManualAction::Auto) control_.clearManual(who);
  // เปิดเองมีเวลาหมดอายุ ปิดเองปิดค้างจนกว่าจะสั่งใหม่ (ถือว่าผู้ใช้ตั้งใจปิด)
  else control_.setManual(who, on, on ? nowMs + (uint64_t)(durationS * 1000.0) : 0);
  evaluate(nowMs, epochSec, tz);
  publishState(nowMs, epochSec, tz);
  return ManualResult::Done;
}

void Cabinet::handleCommand(const std::string& payload, uint64_t nowMs, int64_t epochSec, int tz) {
  JsonDocument doc;
  if (deserializeJson(doc, payload)) return;
  std::string id = doc["command_id"] | "";
  const char* actuator = doc["actuator"] | "";
  const char* action = doc["action"] | "";
  if (std::find(seenCommands_.begin(), seenCommands_.end(), id) != seenCommands_.end()) return ack(id, "failed", "รหัสคำสั่งซ้ำ");
  seenCommands_.push_back(id);
  if (seenCommands_.size() > 200) seenCommands_.pop_front();

  bool isEstop = strcmp(actuator, "estop") == 0;
  if (epochSec <= 0 && !isEstop) return ack(id, "failed", "ตู้ยังไม่ได้ตั้งเวลา");
  // สั่งหยุดฉุกเฉินต้องทำเสมอ แม้นาฬิกาตู้กับเซิร์ฟเวอร์ไม่ตรงกัน
  bool stopNow = isEstop && strcmp(action, "on") == 0;
  if (!stopNow && epochSec > 0 && (double)epochSec > (doc["expires_at"] | 0.0)) return ack(id, "failed", "คำสั่งหมดอายุ");

  if (isEstop) {
    control_.setEstop(strcmp(action, "on") == 0);
  } else if (strcmp(actuator, "fan") == 0 || strcmp(actuator, "pump") == 0) {
    Actuator who = strcmp(actuator, "fan") == 0 ? kFan : kPump;
    ManualAction act = strcmp(action, "auto") == 0 ? ManualAction::Auto : strcmp(action, "on") == 0 ? ManualAction::On : ManualAction::Off;
    double durationS = doc["duration_s"] | (control_.config().manualMinutes * 60.0);
    switch (manual(who, act, durationS, nowMs, epochSec, tz)) {
      case ManualResult::Estop: return ack(id, "failed", "อยู่ในโหมดหยุดฉุกเฉิน");
      case ManualResult::PumpResting: return ack(id, "failed", "ปั๊มอยู่ในช่วงพัก");
      case ManualResult::FanResting: {
        uint32_t wait = control_.fanWaitSeconds(nowMs);
        char reason[96];
        if (wait > 60) snprintf(reason, sizeof(reason), "พัดลมอยู่ในช่วงพัก รออีก %u นาที", (unsigned)((wait + 59) / 60));
        else snprintf(reason, sizeof(reason), "พัดลมอยู่ในช่วงพัก รออีก %u วินาที", (unsigned)wait);
        return ack(id, "failed", reason);
      }
      case ManualResult::Done: return ack(id, "done", "");
    }
  } else {
    return ack(id, "failed", "ไม่รู้จักอุปกรณ์");
  }
  evaluate(nowMs, epochSec, tz);
  publishState(nowMs, epochSec, tz);
  ack(id, "done", "");
}

void Cabinet::onMessage(const std::string& topic, const std::string& payload, uint64_t nowMs, int64_t epochSec,
                        int tz) {
  stampWaiting(nowMs, epochSec, tz);
  if (topic == "command") handleCommand(payload, nowMs, epochSec, tz);
  else if (topic == "config") { handleConfig(payload); evaluate(nowMs, epochSec, tz); }
  else if (topic == "server") {
    JsonDocument doc;
    if (!deserializeJson(doc, payload)) serverOnline_ = doc["online"] | false;
    flush();
  }
}

// ตัดสินใจจากค่าเซนเซอร์ล่าสุด แล้วจดแจ้งเตือน/เหตุการณ์ลงคิว
void Cabinet::evaluate(uint64_t nowMs, int64_t epochSec, int tz) {
  if (!polled_) return;  // ยังไม่เคยอ่านเซนเซอร์ ไม่ใช่ "เซนเซอร์เสีย"
  ClockInfo clock = {epochSec > 0, (epochSec + tz * 60) / 60};
  Reading r = last_;
  r.lost = failedPolls_ >= control_.config().lostRounds || !haveGood_;
  control_.step(nowMs, clock, r);

  std::string when = epochSec > 0 ? isoTime(epochSec, tz) : "";
  Alert alerts[kMaxAlerts];
  int na = control_.takeAlerts(alerts, kMaxAlerts);
  for (int i = 0; i < na; i++) {
    JsonDocument d;
    d["type"] = alerts[i].type; d["message"] = alerts[i].message; d["time"] = when;
    std::string out; serializeJson(d, out);
    queue("alert", out);
  }
  Event events[kMaxEvents];
  int ne = control_.takeEvents(events, kMaxEvents);
  for (int i = 0; i < ne; i++) {
    JsonDocument d;
    d["actuator"] = events[i].actuator == kFan ? "fan" : "pump";
    d["on"] = events[i].on; d["reason"] = events[i].reason; d["detail"] = events[i].detail; d["time"] = when;
    std::string out; serializeJson(d, out);
    queue("event", out);
  }
}

void Cabinet::run(uint64_t nowMs, int64_t epochSec, int tz) {
  stampWaiting(nowMs, epochSec, tz);
  evaluate(nowMs, epochSec, tz);
  if (polled_ && nowMs - lastStateMs_ >= kStateIntervalMs) publishState(nowMs, epochSec, tz);
  flush();
}

void Cabinet::publishState(uint64_t nowMs, int64_t epochSec, int tz) {
  lastStateMs_ = nowMs;
  JsonDocument d;
  bool lost = control_.sensorsLost();
  d["time"] = epochSec > 0 ? isoTime(epochSec, tz) : "";
  if (lost) { d["temp"] = nullptr; d["hum"] = nullptr; }
  else { d["temp"] = round1(last_.tempC); d["hum"] = round1(last_.humidityPct); }
  JsonArray sensors = d["sensors"].to<JsonArray>();
  if (!lost) for (int i = 0; i < sampleCount_; i++) if (samples_[i].ok) {
    JsonObject s = sensors.add<JsonObject>();
    s["addr"] = samples_[i].addr; s["temp"] = samples_[i].tempC; s["hum"] = samples_[i].humidityPct;
  }
  d["fan"] = control_.fan(); d["pump"] = control_.pump(); d["estop"] = control_.estop();
  d["mode"] = control_.mode(nowMs);
  JsonArray manual = d["manual"].to<JsonArray>();
  if (control_.hasManual(kFan)) manual.add("fan");
  if (control_.hasManual(kPump)) manual.add("pump");
  d["locked_seconds"] = control_.lockedSeconds(nowMs);
  d["fan_wait_seconds"] = control_.fanWaitSeconds(nowMs);
  if (!simJson_.empty()) { JsonDocument s; if (!deserializeJson(s, simJson_)) d["sim"] = s.as<JsonVariant>(); }
  std::string out;
  serializeJson(d, out);
  transport_->publish("state", out, true);
}

// เซนเซอร์บางตัวเสีย: ครบ lost_rounds รอบติดและยังมีตัวอื่นอ่านได้ -> แจ้งครั้งเดียว (เสียหมดใช้ sensor_lost แทน)
void Cabinet::checkSensors(int64_t epochSec, int tz, bool anyGood) {
  for (int i = 0; i < sampleCount_; i++) {
    uint8_t addr = samples_[i].addr;
    if (addr > 10) continue;
    if (samples_[i].ok) {
      sensorFails_[addr] = 0;
      sensorReported_[addr] = false;
      continue;
    }
    if (sensorFails_[addr] < 1000) sensorFails_[addr]++;
    if (!anyGood || sensorReported_[addr] || sensorFails_[addr] < control_.config().lostRounds) continue;
    sensorReported_[addr] = true;
    char message[192];
    snprintf(message, sizeof(message), "เซนเซอร์ตัวที่ %u อ่านไม่ได้ ใช้ค่าจากตัวที่เหลือ", (unsigned)addr);
    JsonDocument d;
    d["type"] = "sensor_fault"; d["message"] = message; d["time"] = epochSec > 0 ? isoTime(epochSec, tz) : "";
    std::string out; serializeJson(d, out);
    queue("alert", out);
  }
}

void Cabinet::tick(uint64_t nowMs, int64_t epochSec, int tz, const SensorSample* samples, int count) {
  sampleCount_ = count > 10 ? 10 : count;
  float t[10], h[10];
  int good = 0;
  for (int i = 0; i < sampleCount_; i++) {
    samples_[i] = samples[i];
    if (samples[i].ok) { t[good] = samples[i].tempC; h[good] = samples[i].humidityPct; good++; }
  }
  if (good > 0) {
    last_ = {false, medianOf(t, good), medianOf(h, good)};
    haveGood_ = true;
    failedPolls_ = 0;
  } else {
    failedPolls_++;
  }
  polled_ = true;
  checkSensors(epochSec, tz, good > 0);
  stampWaiting(nowMs, epochSec, tz);
  evaluate(nowMs, epochSec, tz);

  // เผื่อ 500 ms กันรอบอ่านที่มาเร็วกว่ากำหนดนิดเดียวทำให้บันทึกเลื่อนไปอีกรอบ
  if (telemetryDue_ || nowMs - lastTelemetryMs_ + 500 >= control_.config().recordSeconds * 1000ULL) {
    telemetryDue_ = false;
    lastTelemetryMs_ = nowMs;
    for (int i = 0; i < sampleCount_; i++) {
      if (!samples_[i].ok) continue;
      JsonDocument d;
      d["addr"] = samples_[i].addr; d["temp"] = samples_[i].tempC; d["hum"] = samples_[i].humidityPct;
      std::string out; serializeJson(d, out);
      queue("telemetry", out);
      outbox_.back().waitingClock = true;  // ใส่เวลาใน stampWaiting
      outbox_.back().atMs = nowMs;
    }
    stampWaiting(nowMs, epochSec, tz);
  }
  publishState(nowMs, epochSec, tz);
  flush();
}

}  // namespace gl
