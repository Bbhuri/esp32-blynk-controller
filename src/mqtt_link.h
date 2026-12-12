// เชื่อมตู้กับ MQTT broker (esp-mqtt ที่มากับ ESP32) ข้อความเข้าถูกพักในคิว แล้วลูปหลักดึงไปให้ gl::Cabinet
// การตั้งค่า broker เก็บในแฟลช ตั้งผ่านหน้า /wifi ของตู้ มีผลหลังรีสตาร์ท
#pragma once

#include <Arduino.h>

#include <string>

#include "cabinet.h"

namespace mqtt_link {

struct Broker {
  String host;
  uint16_t port;
  String user;
  String password;
};

void begin();                                    // โหลดค่า broker และเริ่มต่อเมื่อ Wi-Fi ต่อได้ (ว่าง = ไม่ใช้ MQTT)
bool isConfigured();
bool isConnected();
gl::Transport* transport();                      // ให้ gl::Cabinet ใช้ส่งข้อความ (ทิ้งเมื่อยังไม่ต่อ)

// ดึงข้อความที่รับมา (เรียกจากลูปหลักเท่านั้น) คืน false เมื่อหมด
bool takeMessage(std::string& topic, std::string& payload);
// บอกว่าสถานะการต่อเปลี่ยนไหม (true = เพิ่งหลุด) ใช้แจ้ง Cabinet ว่าเซิร์ฟเวอร์ไม่พร้อม
bool takeDisconnect();

Broker loadBroker();
bool saveBroker(const Broker& broker);          // คืน false ถ้าค่าไม่ถูกต้อง

}  // namespace mqtt_link
