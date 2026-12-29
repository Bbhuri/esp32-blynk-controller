// เมนูหน้าตู้: กดปุ่มไหนแล้วไปหน้าไหน จอแสดงอะไร ไม่พึ่ง Arduino จึงทดสอบการกดปุ่มบน Mac ได้
// กฎปุ่มเดียวกันทุกหน้า: Up/Down = เลื่อนหรือปรับค่า, OK = เลือก/ตกลง, Exit = ย้อนกลับ, FanPump = ไปหน้าสั่งเครื่อง
// จอ LCD ไม่มีอักษรไทย ข้อความบนจอจึงเป็นภาษาอังกฤษ ไม่เกิน 20 ตัวต่อบรรทัด
#pragma once

#include <stdint.h>

#include "cabinet.h"

namespace gl {

constexpr int kPanelRows = 4;
constexpr int kPanelColumns = 20;

enum class Key : uint8_t { FanPump, Up, Down, Ok, Exit };

struct ActuatorView {
  bool on;
  bool hold;            // ผู้ใช้กดปิดค้างไว้
  uint32_t restSec;     // พักอีกกี่วินาที
  uint32_t manualSec;   // ผู้ใช้กดเปิดไว้ เหลืออีกกี่วินาที
  uint32_t waterSec;    // กำลังรดตามเวลา เหลืออีกกี่วินาที (ปั๊มเท่านั้น)
};

struct PanelView {      // ทุกอย่างที่จอต้องแสดง ณ ตอนนี้
  ActuatorView actuators[2];  // เรียงตาม gl::Actuator
  bool estop;
  bool haveReading;     // มีค่าอุณหภูมิ/ความชื้นที่ใช้ได้
  bool sensorsLost;
  float tempC;
  float humidityPct;
  int minuteOfDay;      // -1 = ยังไม่ได้เวลา
  int day;
  int month;
  SensorSample sensors[10];
  int sensorCount;
  char network[21];
  char server[13];
  char mode[8];         // Auto / Manual / Rest / E-STOP
};

// ส่วนของ PanelView ที่มาจากกฎควบคุม (ใช้ร่วมกันระหว่างบอร์ดกับการทดสอบ)
void fillFromControl(PanelView& view, const Control& control, uint64_t nowMs);

class PanelHost {
 public:
  virtual ~PanelHost() {}
  virtual void view(PanelView& out) = 0;
  virtual const Config& config() = 0;
  virtual bool applyConfig(const Config& config) = 0;  // ตรวจ บันทึก และใช้ทันที คืน false ถ้าไม่ผ่าน
  virtual ManualResult manual(Actuator who, ManualAction action) = 0;
  virtual void openWifiSetup() = 0;
  virtual const char* wifiSetupLine(int row) = 0;      // ข้อความ 4 บรรทัดของหน้าตั้งค่า Wi-Fi
};

class Panel {
 public:
  explicit Panel(PanelHost* host) : host_(host) {}

  void press(Key key, uint32_t nowMs);
  void estopChanged(bool on, uint32_t nowMs);  // กลับหน้าหลักพร้อมข้อความ ค่าที่แก้ค้างอยู่ถูกทิ้ง
  void update(uint32_t nowMs);                 // ไม่แตะปุ่มนาน: กลับหน้าหลัก ไม่บันทึก
  void render(uint32_t nowMs, char out[kPanelRows][kPanelColumns + 1]);

  // กำลังปรับตัวเลข: กด Up/Down ค้างแล้วค่าวิ่งต่อเนื่องได้
  bool adjusting() const { return screen_ == Screen::Group && editing_; }

 private:
  // สี่หน้าแรกมีเลขหน้า 1/4 ถึง 4/4 และ Up/Down สลับไปมา
  enum class Screen : uint8_t { Main, Sensors, Status, Settings, Device, Action, Menu, Group, Save, Wifi };

  void go(Screen screen, int cursor = 0);
  void say(const char* l0, const char* l1, const char* l2, uint32_t nowMs);
  void move(Key key, int count);
  void openGroup(int group);
  void leaveGroup(bool toDevice);
  void finishLeaving();
  void save(uint32_t nowMs);
  void act(uint32_t nowMs);
  bool dirty() const;
  Config draftConfig() const;
  void formatField(uint8_t field, char* out, int size) const;
  void stepField(uint8_t field, int direction);
  float getField(uint8_t field) const;
  void setField(uint8_t field, float value);

  PanelHost* host_;
  Screen screen_ = Screen::Main;
  int cursor_ = 0;
  int group_ = 0;
  bool toDevice_ = false;              // ออกจากหมวดเพราะกดปุ่ม Fan/Pump (ไม่ใช่ Exit)
  Actuator device_ = kFan;
  bool editing_ = false;
  float before_ = 0;                   // ค่าก่อนแก้ช่องนี้ (Exit = คืนค่าเดิม)
  Config base_ = {};                   // ค่าตอนเข้าหมวด ใช้ดูว่ามีอะไรเปลี่ยนไหม
  Config draft_ = {};                  // สำเนาที่กำลังแก้ ยังไม่มีผลกับตู้
  int16_t times_[kMaxWaterTimes] = {}; // นาทีของวัน หรือ -1 = ไม่ใช้ช่องนี้
  uint32_t lastKeyMs_ = 0;
  bool noticeOn_ = false;
  uint32_t noticeAtMs_ = 0;
  char notice_[3][kPanelColumns + 1] = {};
};

}  // namespace gl
