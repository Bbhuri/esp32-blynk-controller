#include "time_sync.h"

#include <time.h>

namespace time_sync {

namespace {
constexpr time_t kMinValidEpoch = 1700000000;  // ก่อนปี 2023 ถือว่ายังไม่ได้ซิงก์
}

void begin() {
  // เก็บเวลาเป็น UTC ล้วน (offset 0) ส่วน +7 ชั่วโมงบวกตอนใช้ ตัว SNTP ของ ESP32 ซิงก์ซ้ำเองทุก 3 ชั่วโมง (ค่าใน SDK)
  configTime(0, 0, "pool.ntp.org", "time.google.com", "time.cloudflare.com");
}

int64_t epochSec() {
  time_t now = time(nullptr);
  return now >= kMinValidEpoch ? (int64_t)now : 0;
}

bool isSynced() { return epochSec() > 0; }

}  // namespace time_sync
