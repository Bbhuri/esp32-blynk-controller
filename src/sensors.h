// จัดการเซนเซอร์หลายตัวบนสาย RS485 เดียวกัน: สแกน, อ่านทุกตัว, หาค่ากลาง (median)
#pragma once

#include <Arduino.h>

struct SensorReading {
  bool ok;
  float tempC;
  float humidityPct;
  SensorReading() : ok(false), tempC(NAN), humidityPct(NAN) {}
};

namespace sensors {

void begin();  // เปิด UART2 และกำหนดให้ถาม address 1, 2, 3 เสมอ (ตามป้ายเลขบนกล่องเซนเซอร์)
void scan();   // ถาม address 1..kMaxSensorAddress ตัวไหนตอบก็เพิ่มเข้ารายการที่ต้องถาม
void poll();   // อ่านทุกตัวในรายการ แล้วคำนวณค่ากลาง

bool isPolled(uint8_t address);
const SensorReading& reading(uint8_t address);  // ค่าล่าสุดของ address นี้
int polledCount();                              // จำนวนเซนเซอร์ที่ต้องถาม
int okCount();                                  // จำนวนที่ตอบรอบล่าสุด

// ค่ากลาง (median) ของเซนเซอร์ที่ตอบ ใช้ hasData() เช็กก่อน
bool hasData();                // เคยอ่านได้อย่างน้อยหนึ่งครั้ง
float temperatureC();
float humidityPct();
bool isDataStale();            // ยังไม่เคยอ่านได้ หรืออ่านไม่ได้นานเกิน kSensorLostTimeoutMs

}  // namespace sensors
