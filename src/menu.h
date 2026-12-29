// ต่อปุ่มและจอ LCD เข้ากับเมนู หน้าต่างๆ และกฎปุ่มอยู่ใน lib/gl_core/src/panel.cpp (ทดสอบบน Mac)
#pragma once

namespace menu {

void begin();   // แสดงหน้าหลัก
void update();  // เรียกใน loop(): อ่านปุ่ม จัดการเมนู วาดจอ

}  // namespace menu
