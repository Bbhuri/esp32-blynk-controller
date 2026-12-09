// เมนูหน้าตู้: ปุ่มกด + จอ LCD (หน้าหลัก / หน้าค่าสด / แก้ค่า) และปุ่ม Add Device กดค้างเปิด Wi-Fi ตั้งค่า
#pragma once

namespace menu {

void begin();   // แสดงหน้าหลัก
void update();  // เรียกใน loop(): อ่านปุ่ม จัดการเมนู วาดจอ

}  // namespace menu
