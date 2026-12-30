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

enum class ManualAction : uint8_t { Auto, Off, On };
enum class ManualResult : uint8_t { Done, Estop, PumpResting, FanResting };  // นอกจาก Done คือถูกปฏิเสธ

// เซิร์ฟเวอร์นับว่าตู้ออฟไลน์เมื่อไม่ได้ state เกิน 8 วินาที จึงต้องส่งถี่กว่านั้นเสมอ ไม่ให้ผู้ใช้ตั้งเอง
constexpr uint32_t kStateIntervalMs = 3000;

class Cabinet {
 public:
  explicit Cabinet(Transport* transport, size_t outboxMax = 360, const Config& config = defaultConfig());

  // ข้อความที่ตู้ต้องรับ topic คือส่วนหลัง "gl/gh1/" (command, config, server)
  void onMessage(const std::string& topic, const std::string& payload, uint64_t nowMs, int64_t epochSec,
                 int tzOffsetMin);

  // เรียกบ่อยๆ (อย่างน้อยทุก 1 วินาที): ตัดสินตามกฎจากค่าเซนเซอร์ล่าสุด และส่ง state เมื่อถึงรอบ
  void run(uint64_t nowMs, int64_t epochSec, int tzOffsetMin);

  // เรียกทุกรอบอ่านเซนเซอร์ ทุก config().checkSeconds (epochSec <= 0 = นาฬิกายังไม่ตรง)
  void tick(uint64_t nowMs, int64_t epochSec, int tzOffsetMin, const SensorSample* samples, int count);

  // ข้อความ JSON ดิบที่ต้องแนบใน state เป็นคีย์ "sim" (เฉพาะตู้เสมือน) ว่าง = ไม่แนบ
  void setSimJson(const std::string& json) { simJson_ = json; }

  // แก้ค่าตั้งที่หน้าตู้ แล้วส่งค่าไปเซิร์ฟเวอร์เมื่อออนไลน์ คืน false ถ้าไม่ผ่านการตรวจ
  // epochSec <= 0 (นาฬิกายังไม่ตรง) ก็แก้ได้ โดยเวลาแก้จะเป็นค่าเดิม + 1
  bool setLocalConfig(const Config& config, int64_t epochSec);

  // ผู้ใช้สั่งพัดลม/ปั๊มเอง ใช้กฎเดียวกันทั้งจากเว็บและปุ่มหน้าตู้ (ปุ่มหน้าตู้ไม่ต้องมีนาฬิกา)
  // On มีผล durationS วินาที, Off ปิดค้างจนกว่าจะสั่งใหม่, Auto คืนให้กฎอัตโนมัติ
  ManualResult manual(Actuator who, ManualAction action, double durationS, uint64_t nowMs, int64_t epochSec, int tz);

  Control& control() { return control_; }
  size_t outboxSize() const { return outbox_.size(); }
  bool serverOnline() const { return serverOnline_; }

 private:
  // waitingClock = ค่าเซนเซอร์ที่อ่านตอนยังไม่มีเวลา รอใส่ read_at/seq เมื่อได้เวลา (atMs = เวลาที่อ่าน นับจากเปิดเครื่อง)
  struct Queued { std::string topic; std::string payload; bool waitingClock; uint64_t atMs; };

  void evaluate(uint64_t nowMs, int64_t epochSec, int tz);
  void publishState(uint64_t nowMs, int64_t epochSec, int tz);
  void queue(const char* topic, const std::string& payload);
  void handleCommand(const std::string& payload, uint64_t nowMs, int64_t epochSec, int tz);
  void handleConfig(const std::string& payload);
  void ack(const std::string& id, const char* status, const char* reason);
  void flush();
  void stampWaiting(uint64_t nowMs, int64_t epochSec, int tz);
  void publishConfigState();
  void checkSensors(int64_t epochSec, int tz, bool anyGood);
  static std::string isoTime(int64_t epochSec, int tz);

  Transport* transport_;
  size_t outboxMax_;
  uint64_t lastStateMs_ = 0;
  bool polled_ = false;  // อ่านเซนเซอร์ครบรอบแรกแล้วหรือยัง ก่อนหน้านั้นยังไม่ตัดสินอะไร
  Control control_;
  std::deque<Queued> outbox_;
  std::deque<std::string> seenCommands_;
  bool serverOnline_ = false;
  bool configDirty_ = false;  // มีค่าที่แก้ที่ตู้ รอส่งให้เซิร์ฟเวอร์
  uint64_t lastTelemetryMs_ = 0;
  bool telemetryDue_ = true;
  uint32_t seq_ = 0;
  int failedPolls_ = 0;
  uint16_t sensorFails_[11] = {};  // อ่านไม่ได้ติดกันกี่รอบ แยกตาม address (ช่อง 0 ไม่ใช้)
  bool sensorReported_[11] = {};   // แจ้ง sensor_fault ของตัวนี้ไปแล้ว
  bool haveGood_ = false;
  Reading last_;
  SensorSample samples_[10];
  int sampleCount_ = 0;
  std::string simJson_;
};

}  // namespace gl
