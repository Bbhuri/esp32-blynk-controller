// Wi-Fi ที่ไม่บล็อกการควบคุม: ต่อ Wi-Fi ของที่ตู้ ถ้าต่อไม่ได้เปิด Wi-Fi ตั้งค่า (Controller-Setup)
#pragma once

#include <Arduino.h>

namespace wifi_service {

void begin();   // โหลด Wi-Fi ที่บันทึกไว้ แล้วเริ่มต่อโดยไม่รอ (ถ้ายังไม่เคยตั้ง เปิด Wi-Fi ตั้งค่าเลย)
void update();  // เรียกใน loop(): ต่อใหม่เมื่อหลุด, เปิด/ปิด Wi-Fi ตั้งค่าตามสถานการณ์

bool isConnected();
bool isSetupApActive();
void startSetupAp();                 // เปิด Wi-Fi ตั้งค่า (ไม่ลบ Wi-Fi เดิม)
void requestSetupAp();               // ผู้ใช้กดปุ่มเปิดเอง: ไม่ปิดเองทันทีแม้ Wi-Fi ของที่ตู้ต่ออยู่
String localIpString();              // IP ของบอร์ดในเครือข่ายที่ตู้

// บันทึก Wi-Fi ของที่ตู้ลงแฟลช (มีผลหลังรีสตาร์ท) คืน false ถ้าค่าไม่ถูกต้อง
bool saveCredentials(const String& ssid, const String& password);

}  // namespace wifi_service
