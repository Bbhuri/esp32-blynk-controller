#include "xymd02.h"

#include "config.h"

namespace xymd02 {

namespace {

// CRC-16 ของ Modbus (พหุนาม 0xA001)
uint16_t crc16(const uint8_t* data, size_t length) {
  uint16_t crc = 0xFFFF;
  for (size_t i = 0; i < length; i++) {
    crc ^= data[i];
    for (int bit = 0; bit < 8; bit++) crc = (crc & 1) ? (crc >> 1) ^ 0xA001 : crc >> 1;
  }
  return crc;
}

}  // namespace

void begin() { Serial2.begin(config::kRs485Baud, SERIAL_8N1, config::kRs485RxPin, config::kRs485TxPin); }

// ขอ: [addr][0x04][0x00 0x01][0x00 0x02][CRC ต่ำ][CRC สูง]   (อ่าน input register 1-2)
// ตอบ: [addr][0x04][0x04][T สูง][T ต่ำ][H สูง][H ต่ำ][CRC ต่ำ][CRC สูง]  ค่าเป็นหน่วย 0.1
bool read(uint8_t address, float& tempC, float& humidityPct) {
  uint8_t request[8] = {address, 0x04, 0x00, 0x01, 0x00, 0x02, 0, 0};
  uint16_t requestCrc = crc16(request, 6);
  request[6] = requestCrc & 0xFF;
  request[7] = requestCrc >> 8;

  while (Serial2.available()) Serial2.read();  // ล้างข้อมูลค้าง
  Serial2.write(request, sizeof(request));
  Serial2.flush();

  uint8_t response[9];
  size_t received = 0;
  uint32_t startMs = millis();
  while (received < sizeof(response) && millis() - startMs < config::kModbusResponseTimeoutMs) {
    if (Serial2.available()) response[received++] = Serial2.read();
  }
  if (received != sizeof(response)) return false;
  if (response[0] != address || response[1] != 0x04 || response[2] != 4) return false;

  uint16_t responseCrc = response[7] | (response[8] << 8);
  if (crc16(response, 7) != responseCrc) return false;

  int16_t rawTemp = (int16_t)((response[3] << 8) | response[4]);  // เซ็นเผื่อติดลบ
  int16_t rawHumidity = (int16_t)((response[5] << 8) | response[6]);
  tempC = rawTemp / 10.0f;
  humidityPct = rawHumidity / 10.0f;
  return humidityPct >= 0.0f && humidityPct <= 100.0f && tempC > -40.0f && tempC < 125.0f;
}

}  // namespace xymd02
