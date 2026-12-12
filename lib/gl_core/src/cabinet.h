// สมองของตู้: รับข้อความจากเซิร์ฟเวอร์ (command/config/server) ส่งข้อความออก (state/telemetry/alert/event/ack)
// เก็บคิวส่งย้อนหลังตอนเซิร์ฟเวอร์ไม่พร้อม ไม่พึ่ง Arduino ใช้ร่วมกันระหว่างบอร์ดจริงกับตู้เสมือนบน Mac
// โปรโตคอลตรงกับ demo/simulator/device_sim.py ทุกหัวข้อ (gl/gh1/...)
#pragma once

#include <stdint.h>

#include <deque>
#include <string>

#include "config_model.h"
#include "control.h"

namespace gl {

class Transport {
 public:
  virtual ~Transport() {}
  virtual bool connected() = 0;
  virtual void publish(const char* topic, const std::string& payload, bool retain) = 0;
};

struct SensorSample {
  uint8_t addr;
  bool ok;
  float tempC;
  float humidityPct;
};

struct Timing {
  uint32_t telemetryMs = 60000;  // บันทึกค่าเซนเซอร์ทุกกี่ ms (demo ใช้ 5000)
  size_t outboxMax = 360;        // จำนวนข้อความที่เก็บได้ตอนเน็ตหลุด
  int lostPolls = 3;             // อ่านเซนเซอร์ไม่ได้กี่รอบติดจึงถือว่าเสีย
  uint32_t commandDefaultMs = 300000;
};

class Cabinet {
 public:
  Cabinet(Transport* transport, const Timing& timing = Timing());

  // ข้อความที่ตู้ต้องรับ topic คือส่วนหลัง "gl/gh1/" (command, config, server)
  void onMessage(const std::string& topic, const std::string& payload, uint64_t nowMs, int64_t epochSec,
                 int tzOffsetMin);

  // เรียกทุกรอบอ่านเซนเซอร์ (epochSec <= 0 = นาฬิกายังไม่ตรง)
  void tick(uint64_t nowMs, int64_t epochSec, int tzOffsetMin, const SensorSample* samples, int count);

  // ข้อความ JSON ดิบที่ต้องแนบใน state เป็นคีย์ "sim" (เฉพาะตู้เสมือน) ว่าง = ไม่แนบ
  void setSimJson(const std::string& json) { simJson_ = json; }

  // แก้ค่าตั้งที่หน้าตู้ แล้วส่งค่าไปเซิร์ฟเวอร์เมื่อออนไลน์ คืน false ถ้าไม่ผ่านการตรวจ
  // epochSec <= 0 (นาฬิกายังไม่ตรง) ก็แก้ได้ โดยเวลาแก้จะเป็นค่าเดิม + 1
  bool setLocalConfig(const Config& config, int64_t epochSec);

  Control& control() { return control_; }
  size_t outboxSize() const { return outbox_.size(); }
  bool serverOnline() const { return serverOnline_; }

 private:
  struct Queued { std::string topic; std::string payload; };

  void evaluate(uint64_t nowMs, int64_t epochSec, int tz);
  void publishState(uint64_t nowMs, int64_t epochSec, int tz);
  void queue(const char* topic, const std::string& payload);
  void handleCommand(const std::string& payload, uint64_t nowMs, int64_t epochSec, int tz);
  void handleConfig(const std::string& payload);
  void ack(const std::string& id, const char* status, const char* reason);
  void flush();
  void publishConfigState();
  static std::string isoTime(int64_t epochSec, int tz);

  Transport* transport_;
  Timing timing_;
  Control control_;
  std::deque<Queued> outbox_;
  std::deque<std::string> seenCommands_;
  bool serverOnline_ = false;
  bool configDirty_ = false;  // มีค่าที่แก้ที่ตู้ รอส่งให้เซิร์ฟเวอร์
  uint64_t lastTelemetryMs_ = 0;
  bool telemetryDue_ = true;
  uint32_t seq_ = 0;
  int failedPolls_ = 0;
  bool haveGood_ = false;
  Reading last_;
  SensorSample samples_[10];
  int sampleCount_ = 0;
  std::string simJson_;
};

}  // namespace gl
