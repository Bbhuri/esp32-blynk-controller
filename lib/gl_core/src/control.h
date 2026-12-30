// กฎควบคุมพัดลม/ปั๊ม แปลจาก demo/simulator/control_logic.py แบบหนึ่งต่อหนึ่ง ไม่พึ่ง Arduino
//
// ลำดับความสำคัญ: หยุดฉุกเฉิน > ตัดปั๊ม/พัดลมตามเวลา > คำสั่งผู้ใช้ > กฎอัตโนมัติ
// ถ้าเซนเซอร์เสียทั้งหมด: ปิดพัดลม แต่ปั๊มยังรดตามเวลาเช้า-เย็น
// เวลาทั้งหมดเป็นมิลลิวินาทีนับจากเปิดเครื่อง (64 บิต ไม่ล้น) ส่วนนาฬิกาจริงใช้เฉพาะเทียบเวลารดน้ำ
#pragma once

#include <stdint.h>

#include "config_model.h"

namespace gl {

enum Actuator { kFan = 0, kPump = 1 };

struct ClockInfo {
  bool valid;            // ซิงก์เวลาแล้วหรือยัง (ยังไม่ซิงก์ = ไม่รดตามเวลา)
  int64_t localMinute;   // นาทีนับจาก epoch ตามเวลาท้องถิ่น (ใช้หาชั่วโมง:นาทีและกันรดซ้ำในนาทีเดียวกัน)
};

struct Reading {
  bool lost;             // เซนเซอร์เสียทั้งหมด
  float tempC;
  float humidityPct;
};

struct Event {           // พัดลม/ปั๊มเปลี่ยนสถานะ พร้อมรหัสเหตุผล (หน้าเว็บแปลเป็นข้อความ)
  uint8_t actuator;
  bool on;
  char reason[16];
  char detail[12];
};

struct Alert {
  char type[24];
  char message[192];  // ภาษาไทยตัวละ 3 ไบต์
};

constexpr int kMaxEvents = 8;
constexpr int kMaxAlerts = 8;

class Control {
 public:
  explicit Control(const Config& config = defaultConfig());

  void setConfig(const Config& config) { config_ = config; }
  const Config& config() const { return config_; }

  // เวลาเป็น ms ตั้งแต่เปิดเครื่อง
  void step(uint64_t nowMs, const ClockInfo& clock, const Reading& reading);

  // คำสั่งผู้ใช้: expiresAtMs = 0 หมายถึงค้างจนกว่าจะสั่งใหม่
  void setManual(Actuator who, bool on, uint64_t expiresAtMs);
  void clearManual(Actuator who);
  void setEstop(bool on);

  // กู้สถานะหลังรีบูต: ถ้าบูตมาตอนยังพักปั๊มอยู่ ให้พักเต็มเวลาอีกรอบ (ไม่ต้องมีนาฬิกา)
  void restoreRest(uint64_t nowMs);

  bool fan() const { return fan_; }
  bool pump() const { return pump_; }
  bool estop() const { return estop_; }
  bool hasManual(Actuator who) const { return manual_[who].active; }
  // ผู้ใช้กดปิดไว้: ปิดค้างจนกว่าจะสั่งใหม่ (ไม่หมดอายุ)
  bool heldOff(Actuator who) const { return manual_[who].active && !manual_[who].on; }
  uint32_t lockedSeconds(uint64_t nowMs) const;
  bool resting(uint64_t nowMs) const { return nowMs < lockedUntilMs_; }
  // พัดลมเพิ่งปิด: อีกกี่วินาทีจึงเปิดใหม่ได้ (ปัดขึ้น, 0 = เปิดได้)
  uint32_t fanWaitSeconds(uint64_t nowMs) const;
  // ผู้ใช้กดเปิดไว้ เหลืออีกกี่วินาที (0 = ไม่ได้กดเปิด)
  uint32_t manualSeconds(Actuator who, uint64_t nowMs) const;
  // รอบรดตามเวลาเหลืออีกกี่วินาที (0 = ไม่ได้อยู่ในรอบ)
  uint32_t wateringSeconds(uint64_t nowMs) const;
  bool sensorsLost() const { return sensorsLost_; }
  const char* mode(uint64_t nowMs) const;  // ข้อความภาษาไทยสำหรับหน้าจอ/สถานะ

  // ดึงเหตุการณ์และแจ้งเตือนที่เกิดตั้งแต่ครั้งก่อน (คืนจำนวน แล้วเคลียร์)
  int takeEvents(Event* out, int max);
  int takeAlerts(Alert* out, int max);

 private:
  uint64_t wateringEndMs() const { return wateringSinceMs_ + (uint64_t)(config_.waterMinutes * 60000.0f); }
  struct Manual {
    bool active;
    bool on;
    uint64_t expiresAtMs;  // 0 = ไม่หมดอายุ
  };

  void addEvent(Actuator who, bool on, const char* reason, const char* detail);
  void addAlert(const char* type, const char* message);
  void record(bool fan, bool pump, int minuteOfDay, const Reading& r, const bool expired[2], bool cut,
              bool fanCut);

  Config config_;
  bool estop_ = false;
  bool fan_ = false;
  bool pump_ = false;
  Manual manual_[2];
  bool humidityDemand_ = false;
  bool fanStopped_ = false;   // เคยปิดพัดลมตั้งแต่เปิดเครื่องหรือยัง
  uint64_t fanOffAtMs_ = 0;
  bool fanWaiting_ = false;   // กฎอัตโนมัติอยากเปิดแต่ยังพักอยู่
  uint64_t fanSinceMs_ = 0;   // เวลาที่พัดลมเปลี่ยนจากปิดเป็นเปิดครั้งล่าสุด
  bool fanCut_ = false;       // การปิดครั้งล่าสุดมาจากการเปิดครบเวลา จึงต้องพักนานกว่า
  bool pumpSinceValid_ = false;
  uint64_t pumpSinceMs_ = 0;
  uint64_t lockedUntilMs_ = 0;
  bool watering_ = false;         // อยู่ในรอบรดตามเวลา
  uint64_t wateringSinceMs_ = 0;  // รอบนี้เริ่มเมื่อไร (เวลาจบคิดจากค่าตั้งปัจจุบัน แก้ระหว่างรดจึงมีผลทันที)
  int64_t lastWaterMinute_ = -1;
  bool sensorsLost_ = false;
  char pumpOnReason_[16];
  Event events_[kMaxEvents];
  int eventCount_ = 0;
  Alert alerts_[kMaxAlerts];
  int alertCount_ = 0;
};

}  // namespace gl
