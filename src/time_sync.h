// เวลาจริงของตู้จาก NTP (เขตเวลา UTC+7) ตู้ไม่มีแบตเตอรี่นาฬิกา ไฟดับแล้วต้องขอเวลาใหม่ทุกครั้ง
#pragma once

#include <Arduino.h>

namespace time_sync {

constexpr int kTzOffsetMin = 7 * 60;

void begin();             // ตั้งค่า NTP (เรียกครั้งเดียว ตัวจริงจะขอเวลาเมื่อ Wi-Fi ต่อได้ และซิงก์ซ้ำเองเป็นระยะ)
int64_t epochSec();       // วินาทีนับจาก 1970 (UTC) คืน 0 ถ้ายังไม่เคยได้เวลา
bool isSynced();

}  // namespace time_sync
