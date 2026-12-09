#include "sensors.h"

#include "config.h"
#include "xymd02.h"

namespace sensors {

namespace {

bool polled_[config::kMaxSensorAddress + 1];  // ใช้ address เป็น index (ช่อง 0 ไม่ใช้)
SensorReading readings_[config::kMaxSensorAddress + 1];

float medianTempC_ = NAN;
float medianHumidityPct_ = NAN;
uint32_t lastGoodReadingMs_ = 0;
bool hasData_ = false;

// ค่ากลางของอาเรย์ (เรียงในที่เดิม) n >= 1 ถ้า n เป็นคู่ เฉลี่ยสองตัวกลาง
float medianOf(float* values, int count) {
  for (int i = 1; i < count; i++) {
    float key = values[i];
    int j = i - 1;
    while (j >= 0 && values[j] > key) {
      values[j + 1] = values[j];
      j--;
    }
    values[j + 1] = key;
  }
  return (count % 2) ? values[count / 2] : (values[count / 2 - 1] + values[count / 2]) / 2.0f;
}

}  // namespace

void begin() {
  xymd02::begin();
  polled_[1] = polled_[2] = polled_[3] = true;
}

void scan() {
  for (uint8_t address = 1; address <= config::kMaxSensorAddress; address++) {
    float tempC, humidityPct;
    if (xymd02::read(address, tempC, humidityPct)) {
      polled_[address] = true;
      Serial.printf("scan: พบเซนเซอร์ address %u  T=%.1f H=%.1f\n", address, tempC, humidityPct);
    }
    delay(20);
  }
}

void poll() {
  float temps[config::kMaxSensorAddress];
  float humidities[config::kMaxSensorAddress];
  int goodCount = 0;

  for (uint8_t address = 1; address <= config::kMaxSensorAddress; address++) {
    if (!polled_[address]) continue;
    float tempC, humidityPct;
    SensorReading& r = readings_[address];
    if (xymd02::read(address, tempC, humidityPct)) {
      r.ok = true;
      r.tempC = tempC;
      r.humidityPct = humidityPct;
      temps[goodCount] = tempC;
      humidities[goodCount] = humidityPct;
      goodCount++;
    } else {
      r.ok = false;
      r.tempC = NAN;
      r.humidityPct = NAN;
    }
    delay(10);
  }

  if (goodCount > 0) {
    medianTempC_ = medianOf(temps, goodCount);
    medianHumidityPct_ = medianOf(humidities, goodCount);
    lastGoodReadingMs_ = millis();
    hasData_ = true;
  }
}

bool isPolled(uint8_t address) { return address >= 1 && address <= config::kMaxSensorAddress && polled_[address]; }

const SensorReading& reading(uint8_t address) { return readings_[address]; }

int polledCount() {
  int count = 0;
  for (uint8_t a = 1; a <= config::kMaxSensorAddress; a++) count += polled_[a];
  return count;
}

int okCount() {
  int count = 0;
  for (uint8_t a = 1; a <= config::kMaxSensorAddress; a++) count += (polled_[a] && readings_[a].ok);
  return count;
}

bool hasData() { return hasData_; }
float temperatureC() { return medianTempC_; }
float humidityPct() { return medianHumidityPct_; }

bool isDataStale() { return !hasData_ || (millis() - lastGoodReadingMs_ > config::kSensorLostTimeoutMs); }

}  // namespace sensors
