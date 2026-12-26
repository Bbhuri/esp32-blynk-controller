#include "wifi_service.h"

#include <Preferences.h>
#include <WiFi.h>

#include "config.h"

namespace wifi_service {

namespace {

String ssid_;
String password_;
bool setupApActive_ = false;
bool setupApRequested_ = false;
uint32_t setupApRequestedMs_ = 0;
uint32_t downSinceMs_ = 0;  // เวลาที่เริ่มไม่มีเครือข่าย (นับใหม่ทุกครั้งที่หลุด ไม่ใช่นับจากบูต)
uint32_t lastRetryMs_ = 0;

void loadCredentials() {
  Preferences prefs;
  prefs.begin("wifi", true);
  ssid_ = prefs.getString("ssid", "");
  password_ = prefs.getString("pass", "");
  prefs.end();
}

void connectToStation() {
  WiFi.mode(setupApActive_ ? WIFI_AP_STA : WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(ssid_.c_str(), password_.c_str());
}

}  // namespace

void begin() {
  loadCredentials();
  downSinceMs_ = millis();
  lastRetryMs_ = millis();  // ไม่ retry ซ้ำทันทีหลัง begin() เพราะเพิ่งสั่งต่อไป
  if (ssid_.length() == 0) {
    startSetupAp();  // ยังไม่เคยตั้ง Wi-Fi -> เปิด Wi-Fi ตั้งค่าเลย
  } else {
    connectToStation();
  }
}

void update() {
  uint32_t now = millis();
  bool connected = isConnected();

  // ต่อไม่ได้นานเกินกำหนด -> เปิด Wi-Fi ตั้งค่า (ยังพยายามต่อของเดิมต่อไป)
  // นับจากตอนที่หลุดจริง ไม่งั้นเน็ตหลุดแวบเดียวหลังเปิดเครื่องนานๆ จะเปิด AP ทันที
  if (connected) downSinceMs_ = now;
  if (!connected && !setupApActive_ && now - downSinceMs_ > config::kWifiGiveUpMs) startSetupAp();

  if (setupApRequested_ && now - setupApRequestedMs_ > config::kSetupApKeepMs) setupApRequested_ = false;

  // ต่อ Wi-Fi ของที่ตู้ได้แล้ว -> ปิด Wi-Fi ตั้งค่า
  if (connected && setupApActive_ && !setupApRequested_ && ssid_.length() > 0) {
    setupApActive_ = false;
    WiFi.softAPdisconnect(true);
    WiFi.mode(WIFI_STA);
    Serial.printf("ต่อ Wi-Fi ได้แล้ว IP: %s\n", localIpString().c_str());
  }

  if (!connected && ssid_.length() > 0 && now - lastRetryMs_ > config::kWifiRetryIntervalMs) {
    lastRetryMs_ = now;
    WiFi.reconnect();
  }
  // หมายเหตุ: ตอน AP ตั้งค่าเปิดอยู่ การสแกนหา Wi-Fi ของ STA อาจทำให้ AP เปลี่ยนช่องสัญญาณ ผู้ใช้ที่เปิดหน้าตั้งค่าอยู่จะหลุดสั้นๆ
}

bool isConnected() { return WiFi.status() == WL_CONNECTED; }
bool isSetupApActive() { return setupApActive_; }

void startSetupAp() {
  if (setupApActive_) return;
  setupApActive_ = true;
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(config::kSetupApSsid, config::kSetupApPassword);
  Serial.printf("เปิด Wi-Fi ตั้งค่า: %s (รหัส %s) -> http://%s/wifi\n", config::kSetupApSsid,
                config::kSetupApPassword, config::kSetupApAddress);
}

void requestSetupAp() {
  setupApRequested_ = true;
  setupApRequestedMs_ = millis();
  startSetupAp();
}

String localIpString() { return WiFi.localIP().toString(); }

bool saveCredentials(const String& ssid, const String& password) {
  if (ssid.length() == 0 || ssid.length() > 32 || password.length() > 64) return false;
  Preferences prefs;
  prefs.begin("wifi", false);
  prefs.putString("ssid", ssid);
  prefs.putString("pass", password);
  prefs.end();
  return true;
}

}  // namespace wifi_service
