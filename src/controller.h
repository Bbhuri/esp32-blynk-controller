// ตัวต่อระหว่างแกนควบคุม (lib/gl_core) กับฮาร์ดแวร์: อ่านเซนเซอร์ -> ตัดสินใจ -> สั่งรีเลย์
// กฎทั้งหมดอยู่ใน gl::Control (ทดสอบบน Mac) ที่นี่มีแค่การส่งค่าเข้าและนำผลไปสั่งรีเลย์
#pragma once

#include "cabinet.h"
#include "config_model.h"
#include "settings.h"

namespace controller {

void begin();   // โหลดค่าตั้ง กู้สถานะหยุดฉุกเฉิน/พักปั๊มหลังไฟดับ
void update();  // เรียกใน loop() บ่อยๆ: ถึงรอบ (kSensorPollIntervalMs) แล้วอ่านเซนเซอร์และสั่งรีเลย์ให้เอง

// ผู้ใช้แก้เกณฑ์จากหน้าตู้/เว็บในตู้ ผ่านการตรวจแล้วบันทึกและใช้ทันที คืน false ถ้าไม่ผ่าน
bool applyThresholds(const Settings& candidate);

// แก้ค่าตั้งเต็ม (เกณฑ์ เวลารดน้ำ เวลาปั๊ม) จากหน้าตู้ ผ่านการตรวจแล้วบันทึกและซิงก์ คืน false ถ้าไม่ผ่าน
const gl::Config& currentConfig();
bool applyConfig(const gl::Config& candidate);

// สถานะสำหรับแสดงบนจอ
const char* modeText();       // "Auto" / "Manual" / "Rest" / "E-STOP" (ภาษาอังกฤษ เพราะ LCD ไม่มีอักษรไทย)
uint32_t restSeconds();       // เวลาพักปั๊มที่เหลือ
bool sensorsLost();
bool serverOnline();          // เซิร์ฟเวอร์ออนไลน์ผ่าน MQTT
bool fanHeldOff();             // ผู้ใช้กดปิดค้างไว้
bool pumpHeldOff();

// สั่งพัดลม/ปั๊มจากปุ่มหน้าตู้ สั่งรีเลย์ทันที คืนเหตุผลถ้าถูกปฏิเสธ (หยุดฉุกเฉิน หรืออยู่ในช่วงพัก)
gl::ManualResult manualCommand(gl::Actuator who, gl::ManualAction action);
bool isManual(gl::Actuator who);
uint32_t fanWaitSeconds();    // พัดลมต้องพักอีกกี่วินาทีจึงเปิดได้

// ตั้งหรือยกเลิกหยุดฉุกเฉินจากหน้าตู้ (บันทึกให้รอดหลังไฟดับ)
void setEstop(bool on);
bool estopActive();

}  // namespace controller
