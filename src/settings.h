// ค่าตั้งที่ผู้ใช้แก้ได้ (เกณฑ์เปิด/ปิดพัดลมและปั๊ม) เก็บในแฟลช
#pragma once

#include <Arduino.h>

struct Settings {
  float fanOnTempC;          // อุณหภูมิสูงกว่านี้ -> เปิดพัดลม
  float fanOffTempC;         // อุณหภูมิต่ำกว่านี้ -> ปิดพัดลม
  float pumpOnHumidityPct;   // ความชื้นต่ำกว่านี้ -> เปิดปั๊ม
  float pumpOffHumidityPct;  // ความชื้นสูงกว่านี้ -> ปิดปั๊ม
};

namespace settings {

Settings defaults();                    // ค่าเริ่มต้น (ตรงกับจอเดิม: T 33-36, H 35-40)
void load();                            // อ่านจากแฟลช (ไม่เคยบันทึก -> ใช้ค่าเริ่มต้น)
const Settings& current();              // ค่าที่ใช้อยู่ตอนนี้
bool isValid(const Settings& candidate);  // ตรวจว่าเกณฑ์สมเหตุสมผล (ปิด < เปิด และอยู่ในช่วง)
bool apply(const Settings& candidate);  // ตรวจ -> ใช้ -> บันทึกแฟลช คืน false ถ้าไม่ผ่าน

}  // namespace settings
