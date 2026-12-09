// จอ LCD 20x4 (I2C) ชั้นล่างสุด: หา address, พิมพ์ทีละบรรทัด ไม่มีตรรกะเมนู
#pragma once

#include <Arduino.h>

namespace lcd_display {

void begin();                              // เริ่ม I2C และหาจอที่ 0x27 / 0x3F (ไม่พบก็ข้ามไป ระบบยังทำงาน)
bool isAvailable();
void clear();
void printLine(uint8_t row, const char* text);  // เติมช่องว่างให้ครบ 20 ตัว ลบตัวอักษรเก่าที่ค้าง

}  // namespace lcd_display
