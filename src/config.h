// ค่าคงที่ทั้งหมดของโปรเจกต์ (ขา, เวลา, ชื่อ Wi-Fi) รวมไว้ที่เดียว
//
// กติกาตั้งชื่อทั้งโปรเจกต์:
//   - namespace: ตัวพิมพ์เล็ก  เช่น relays, sensors     (ไฟล์ .h/.cpp ใช้ชื่อเดียวกับ namespace)
//   - ฟังก์ชัน/ตัวแปร: camelCase  เช่น setFan, lastGoodMs
//   - ค่าคงที่: kCamelCase  เช่น kFanRelayPin
//   - ตัวแปรภายในไฟล์ .cpp (ไม่ให้ไฟล์อื่นเห็น): ลงท้ายด้วย _  เช่น mode_
//   - หน่วยอยู่ท้ายชื่อ: Ms (มิลลิวินาที), C (องศาเซลเซียส), Pct (เปอร์เซ็นต์)
#pragma once

#include <Arduino.h>

namespace config {

// ---------- รีเลย์ (active-low: LOW = เปิด) ----------
constexpr int kFanRelayPin = 19;   // IN1 -> พัดลม
constexpr int kPumpRelayPin = 18;  // IN2 -> ปั๊ม
constexpr bool kRelayActiveLow = true;

// ---------- RS485 / เซนเซอร์ ----------
constexpr int kRs485RxPin = 16;
constexpr int kRs485TxPin = 17;
constexpr uint32_t kRs485Baud = 9600;
constexpr uint8_t kMaxSensorAddress = 10;               // สแกน address 1..10 ตอนเปิดเครื่อง
constexpr uint32_t kModbusResponseTimeoutMs = 400;
// รอบอ่านเซนเซอร์และจำนวนรอบที่ถือว่าเสีย ผู้ใช้ตั้งได้ ค่าเริ่มต้นอยู่ใน gl::defaultConfig()

// ---------- จอ LCD (I2C) ----------
constexpr int kI2cSdaPin = 21;
constexpr int kI2cSclPin = 22;
constexpr uint8_t kLcdColumns = 20;
constexpr uint8_t kLcdRows = 4;
constexpr uint32_t kLcdRefreshMs = 500;

// ---------- ปุ่ม (ต่อลง GND, INPUT_PULLUP) ----------
// เรียงตามตำแหน่งบนตู้จากซ้ายไปขวา (ขาตรวจกับตู้จริงแล้ว หน้าที่ปุ่มเรียงใหม่ 2026-12-29)
constexpr int kButtonFanPumpPin = 32;  // 1: Fan/Pump  (ป้ายเดิม Add Device)
constexpr int kButtonUpPin = 33;       // 2: Up        (ป้ายเดิม Set/Ok)
constexpr int kButtonDownPin = 25;     // 3: Down      (ป้ายเดิม Up/+)
constexpr int kButtonOkPin = 26;       // 4: OK        (ป้ายเดิม Down/-)
constexpr int kButtonExitPin = 27;     // 5: Exit
constexpr uint32_t kButtonDebounceMs = 30;
constexpr uint32_t kButtonRepeatDelayMs = 500;
constexpr uint32_t kButtonRepeatIntervalMs = 120;
constexpr uint32_t kEstopHoldMs = 3000;       // กด Exit ค้าง 3 วินาที = เปิด/ยกเลิกหยุดฉุกเฉิน

// ---------- Wi-Fi ----------
constexpr const char* kSetupApSsid = "Controller-Setup";
constexpr const char* kSetupApPassword = "controller1";
constexpr const char* kSetupApAddress = "192.168.4.1";
constexpr uint32_t kWifiGiveUpMs = 90000;       // ต่อไม่ได้ 90 วินาที -> เปิด Wi-Fi สำหรับตั้งค่า
constexpr uint32_t kSetupApKeepMs = 600000;     // เลือก Add Device ในหน้าตั้งค่าแล้วเปิดค้างไว้ 10 นาที แม้ต่อ Wi-Fi ของที่ตู้ได้อยู่
constexpr uint32_t kWifiRetryIntervalMs = 30000;

}  // namespace config
