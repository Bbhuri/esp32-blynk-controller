#include "web_server.h"

#include <WebServer.h>

#include "config.h"
#include "relays.h"
#include "sensors.h"
#include "controller.h"
#include "mqtt_link.h"
#include "settings.h"
#include "web_pages.h"
#include "wifi_service.h"

namespace web_server {

namespace {

WebServer server_(80);

String numberOrNull(float value) { return isnan(value) ? String("null") : String(value, 1); }
String boolText(bool value) { return value ? "true" : "false"; }

// JSON ที่หน้าเว็บดึงทุก 3 วินาที (key ของ "cfg" ต้องตรงกับ id ช่องกรอกใน web_pages)
String buildStatusJson() {
  const Settings& s = settings::current();

  String json = "{";
  json += "\"temp\":" + numberOrNull(sensors::temperatureC());
  json += ",\"hum\":" + numberOrNull(sensors::humidityPct());
  json += ",\"fan\":" + boolText(relays::fanIsOn());
  json += ",\"pump\":" + boolText(relays::pumpIsOn());

  json += ",\"sensors\":[";
  bool isFirst = true;
  for (uint8_t address = 1; address <= config::kMaxSensorAddress; address++) {
    if (!sensors::isPolled(address)) continue;
    const SensorReading& r = sensors::reading(address);
    if (!isFirst) json += ",";
    isFirst = false;
    json += "{\"addr\":" + String(address) + ",\"ok\":" + boolText(r.ok) + ",\"temp\":" + numberOrNull(r.tempC) +
            ",\"hum\":" + numberOrNull(r.humidityPct) + "}";
  }

  json += "],\"cfg\":{";
  json += "\"fanOnTemp\":" + numberOrNull(s.fanOnTempC);
  json += ",\"fanOffTemp\":" + numberOrNull(s.fanOffTempC);
  json += ",\"pumpOnHum\":" + numberOrNull(s.pumpOnHumidityPct);
  json += ",\"pumpOffHum\":" + numberOrNull(s.pumpOffHumidityPct);
  json += "}}";
  return json;
}

void handleMainPage() { server_.send_P(200, "text/html; charset=utf-8", web_pages::kMainPage); }
void handleStatus() { server_.send(200, "application/json", buildStatusJson()); }

void handleSaveSettings() {
  bool hasAllFields = server_.hasArg("fanOnTemp") && server_.hasArg("fanOffTemp") && server_.hasArg("pumpOnHum") &&
                      server_.hasArg("pumpOffHum");
  Settings candidate;
  candidate.fanOnTempC = server_.arg("fanOnTemp").toFloat();
  candidate.fanOffTempC = server_.arg("fanOffTemp").toFloat();
  candidate.pumpOnHumidityPct = server_.arg("pumpOnHum").toFloat();
  candidate.pumpOffHumidityPct = server_.arg("pumpOffHum").toFloat();

  if (!hasAllFields || !controller::applyThresholds(candidate)) {
    server_.send(400, "text/plain; charset=utf-8", "ค่าไม่ถูกต้อง (ต้อง ปิด < เปิด และอยู่ในช่วงที่สมเหตุสมผล)");
    return;
  }
  server_.sendHeader("Location", "/");
  server_.send(303);
}

void handleMqttInfo() {  // ไม่ส่งรหัสผ่านกลับ
  mqtt_link::Broker b = mqtt_link::loadBroker();
  String json = "{\"host\":\"" + b.host + "\",\"port\":" + String(b.port) + ",\"user\":\"" + b.user + "\"}";
  server_.send(200, "application/json", json);
}

void handleSaveMqtt() {
  mqtt_link::Broker current = mqtt_link::loadBroker();
  mqtt_link::Broker b;
  b.host = server_.arg("host");
  b.host.trim();
  b.port = (uint16_t)server_.arg("port").toInt();
  b.user = server_.arg("user");
  b.password = server_.arg("pass").length() ? server_.arg("pass") : current.password;
  if (!mqtt_link::saveBroker(b)) {
    server_.send(400, "text/plain; charset=utf-8", "ที่อยู่ พอร์ต หรือชื่อผู้ใช้ไม่ถูกต้อง");
    return;
  }
  server_.send(200, "text/plain; charset=utf-8", "บันทึกแล้ว กำลังรีสตาร์ท...");
  delay(800);
  ESP.restart();
}

void handleWifiPage() { server_.send_P(200, "text/html; charset=utf-8", web_pages::kWifiPage); }

void handleSaveWifi() {
  if (!wifi_service::saveCredentials(server_.arg("ssid"), server_.arg("pass"))) {
    server_.send(400, "text/plain; charset=utf-8", "ชื่อหรือรหัสผ่าน Wi-Fi ไม่ถูกต้อง");
    return;
  }
  server_.send(200, "text/plain; charset=utf-8", "บันทึกแล้ว กำลังรีสตาร์ท...");
  delay(800);
  ESP.restart();
}

}  // namespace

void begin() {
  server_.on("/", HTTP_GET, handleMainPage);
  server_.on("/api/status", HTTP_GET, handleStatus);
  server_.on("/save", HTTP_POST, handleSaveSettings);
  server_.on("/wifi", HTTP_GET, handleWifiPage);
  server_.on("/wifi", HTTP_POST, handleSaveWifi);
  server_.on("/api/mqtt", HTTP_GET, handleMqttInfo);
  server_.on("/mqtt", HTTP_POST, handleSaveMqtt);
  server_.begin();
}

void handleClient() { server_.handleClient(); }

}  // namespace web_server
