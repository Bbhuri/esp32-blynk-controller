// ไดรเวอร์เซนเซอร์ XY-MD02 (อุณหภูมิ/ความชื้น) ผ่าน Modbus RTU บน RS485 (UART2)
#pragma once

#include <Arduino.h>

namespace xymd02 {

void begin();  // เปิด UART2 ที่ 9600 8N1 ขา RX/TX ตาม config

// อ่านอุณหภูมิ/ความชื้นจากเซนเซอร์ที่ address นี้ คืน true ถ้าอ่านได้และค่าสมเหตุสมผล
bool read(uint8_t address, float& tempC, float& humidityPct);

}  // namespace xymd02
