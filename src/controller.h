// ตัวต่อระหว่างแกนควบคุม (lib/gl_core) กับฮาร์ดแวร์: อ่านเซนเซอร์ -> ตัดสินใจ -> สั่งรีเลย์
// กฎทั้งหมดอยู่ใน gl::Control (ทดสอบบน Mac) ที่นี่มีแค่การส่งค่าเข้าและนำผลไปสั่งรีเลย์
#pragma once

#include "config_model.h"
#include "settings.h"

namespace controller {

void begin();   // โหลดค่าตั้ง กู้สถานะหยุดฉุกเฉิน/พักปั๊มหลังไฟดับ
void update();  // เรียกใน loop() บ่อยๆ: ถึงรอบ (kSensorPollIntervalMs) แล้วอ่านเซนเซอร์และสั่งรีเลย์ให้เอง

// ผู้ใช้แก้เกณฑ์จากหน้าตู้/เว็บในตู้ ผ่านการตรวจแล้วบันทึกและใช้ทันที คืน false ถ้าไม่ผ่าน
bool applyThresholds(const Settings& candidate);

// ตั้งหรือยกเลิกหยุดฉุกเฉินจากหน้าตู้ (บันทึกให้รอดหลังไฟดับ)
void setEstop(bool on);
bool estopActive();

}  // namespace controller
