// ตัวควบคุมอุณหภูมิ/ความชื้น (เขียนใหม่) - เว็บในตัว ไม่ใช้คลาวด์
//
// ฮาร์ดแวร์ (ได้จากการถอดเฟิร์มแวร์เดิม + รูปถ่าย + ข้อมูลหน้างาน):
//   GPIO19 -> รีเลย์ IN1 -> พัดลม  (คุมตามอุณหภูมิ)   active-low
//   GPIO18 -> รีเลย์ IN2 -> ปั๊ม    (คุมตามความชื้น)   active-low
//   GPIO16 (RX2) / GPIO17 (TX2) -> โมดูล RS485 -> เซนเซอร์ XY-MD02 (Modbus RTU 9600 8N1)
//   GPIO21 (SDA) / GPIO22 (SCL) -> จอ LCD 20x4 แบบ I2C (address 0x27 หรือ 0x3F)
//   ปุ่มกด (ต่อลง GND, ใช้ INPUT_PULLUP):
//     GPIO33 = Set/Ok (ยืนยันจากหน้างาน), GPIO32 = Add Device (ยืนยันจากหน้างาน)
//     GPIO25 = Up/+, GPIO26 = Down/-, GPIO27 = Exit   (อนุมานจากลำดับในโน้ต ยังไม่ยืนยัน)
//
// พฤติกรรมที่ผู้ใช้เลือก:
//   - เปิดเครื่อง/ไฟกลับมา: รีเลย์ "ปิด" ก่อน แล้วตัดสินใจตามเซนเซอร์
//   - เซนเซอร์เสียทั้งหมดเกิน 5 นาที: ปิดพัดลมและปั๊มทั้งหมด
//   - ใช้ "ค่ากลาง (median)" ของเซนเซอร์ แทนค่าเฉลี่ย เพื่อกันค่าเพี้ยนตัวเดียว

#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include <WebServer.h>
#include <Preferences.h>
#include <LiquidCrystal_I2C.h>

// ---------- ขา ----------
static const int PIN_FAN = 19;   // IN1
static const int PIN_PUMP = 18;  // IN2
static const int PIN_RS485_RX = 16;
static const int PIN_RS485_TX = 17;
static const bool RELAY_ACTIVE_LOW = true;
static const int PIN_I2C_SDA = 21;
static const int PIN_I2C_SCL = 22;

static const int PIN_BTN_SET = 33;
static const int PIN_BTN_UP = 25;
static const int PIN_BTN_DOWN = 26;
static const int PIN_BTN_EXIT = 27;
static const int PIN_BTN_ADD = 32;

// ---------- เซนเซอร์ ----------
static const uint8_t MAX_ADDR = 10;  // สแกน address 1..10 ตอนเปิดเครื่อง
static const uint32_t POLL_INTERVAL_MS = 10000;
static const uint32_t SENSOR_LOST_MS = 5UL * 60UL * 1000UL;  // ไม่มีค่าดีเกิน 5 นาที -> ปิดรีเลย์ทั้งหมด

struct SensorReading {
  bool ok = false;
  float temp = NAN;
  float hum = NAN;
};

// ใช้ address เป็น index (ช่อง 0 ไม่ใช้)
static bool polled[MAX_ADDR + 1];
static SensorReading readings[MAX_ADDR + 1];

static float curTemp = NAN, curHum = NAN;  // ค่ากลาง (median) ของเซนเซอร์ที่ตอบ
static uint32_t lastGoodMs = 0;
static bool haveEverRead = false;

// ---------- ค่าตั้ง (เก็บในแฟลช) ----------
struct Settings {
  float tempOff = 33.0f;  // ต่ำกว่านี้ -> ปิดพัดลม
  float tempOn = 36.0f;   // สูงกว่านี้ -> เปิดพัดลม
  float humOn = 35.0f;    // ต่ำกว่านี้ -> เปิดปั๊ม (ค่าบนจอเดิม 35-40)
  float humOff = 40.0f;   // สูงกว่านี้ -> ปิดปั๊ม
};
static Settings cfg;
static Preferences prefs;

static bool fanOn = false;
static bool pumpOn = false;

WebServer server(80);

// ---------- รีเลย์ ----------
static void setRelay(int pin, bool on) {
  digitalWrite(pin, (on ^ RELAY_ACTIVE_LOW) ? HIGH : LOW);
}

static void applyRelays() {
  setRelay(PIN_FAN, fanOn);
  setRelay(PIN_PUMP, pumpOn);
}

// ---------- Modbus RTU ----------
static uint16_t crc16(const uint8_t* d, size_t n) {
  uint16_t crc = 0xFFFF;
  for (size_t i = 0; i < n; i++) {
    crc ^= d[i];
    for (int b = 0; b < 8; b++) crc = (crc & 1) ? (crc >> 1) ^ 0xA001 : crc >> 1;
  }
  return crc;
}

// อ่าน input register 0x0001-0x0002 (อุณหภูมิ, ความชื้น หน่วย 0.1)
static bool readXYMD02(uint8_t addr, float& t, float& h) {
  uint8_t req[8] = {addr, 0x04, 0x00, 0x01, 0x00, 0x02, 0, 0};
  uint16_t c = crc16(req, 6);
  req[6] = c & 0xFF;
  req[7] = c >> 8;

  while (Serial2.available()) Serial2.read();
  Serial2.write(req, sizeof(req));
  Serial2.flush();

  uint8_t resp[9];
  size_t n = 0;
  uint32_t start = millis();
  while (n < sizeof(resp) && millis() - start < 400) {
    if (Serial2.available()) resp[n++] = Serial2.read();
  }
  if (n != sizeof(resp)) return false;
  if (resp[0] != addr || resp[1] != 0x04 || resp[2] != 4) return false;
  uint16_t rc = resp[7] | (resp[8] << 8);
  if (crc16(resp, 7) != rc) return false;

  int16_t rawT = (int16_t)((resp[3] << 8) | resp[4]);
  int16_t rawH = (int16_t)((resp[5] << 8) | resp[6]);
  t = rawT / 10.0f;
  h = rawH / 10.0f;
  return (h >= 0.0f && h <= 100.0f && t > -40.0f && t < 125.0f);
}

// ค่ากลาง (median) ของอาเรย์ (จัดเรียงในที่เดิม) n >= 1
static float medianOf(float* v, int n) {
  for (int i = 1; i < n; i++) {
    float k = v[i];
    int j = i - 1;
    while (j >= 0 && v[j] > k) {
      v[j + 1] = v[j];
      j--;
    }
    v[j + 1] = k;
  }
  return (n % 2) ? v[n / 2] : (v[n / 2 - 1] + v[n / 2]) / 2.0f;
}

// สแกนหาเซนเซอร์ address 1..MAX_ADDR ตอนเปิดเครื่อง เก็บ address ที่ตอบไว้ใน polled[]
// (address 1,2,3 ถูกถามเสมอ ตามป้ายเลขที่เซนเซอร์จริง)
static void scanSensors() {
  polled[1] = polled[2] = polled[3] = true;
  for (uint8_t a = 1; a <= MAX_ADDR; a++) {
    float t, h;
    if (readXYMD02(a, t, h)) {
      polled[a] = true;
      Serial.printf("scan: พบเซนเซอร์ address %u  T=%.1f H=%.1f\n", a, t, h);
    }
    delay(20);
  }
}

static int polledCount() {
  int n = 0;
  for (uint8_t a = 1; a <= MAX_ADDR; a++) n += polled[a];
  return n;
}

static int okCount() {
  int n = 0;
  for (uint8_t a = 1; a <= MAX_ADDR; a++) n += (polled[a] && readings[a].ok);
  return n;
}

static void pollSensors() {
  float ts[MAX_ADDR], hs[MAX_ADDR];
  int good = 0;
  for (uint8_t a = 1; a <= MAX_ADDR; a++) {
    if (!polled[a]) continue;
    float t, h;
    if (readXYMD02(a, t, h)) {
      readings[a].ok = true;
      readings[a].temp = t;
      readings[a].hum = h;
      ts[good] = t;
      hs[good] = h;
      good++;
    } else {
      readings[a].ok = false;
      readings[a].temp = NAN;
      readings[a].hum = NAN;
    }
    delay(10);
  }
  if (good > 0) {
    curTemp = medianOf(ts, good);
    curHum = medianOf(hs, good);
    lastGoodMs = millis();
    haveEverRead = true;
  }
}

// ---------- ตรรกะควบคุม (มี hysteresis) ----------
static void control() {
  bool sensorLost = !haveEverRead || (millis() - lastGoodMs > SENSOR_LOST_MS);
  if (sensorLost) {
    // ความปลอดภัย (ผู้ใช้เลือก): ไม่มีข้อมูลเซนเซอร์ -> ปิดทั้งหมด
    fanOn = false;
    pumpOn = false;
  } else {
    if (curTemp > cfg.tempOn) fanOn = true;
    else if (curTemp < cfg.tempOff) fanOn = false;

    if (curHum < cfg.humOn) pumpOn = true;
    else if (curHum > cfg.humOff) pumpOn = false;
  }
  applyRelays();
}

// ---------- ค่าตั้ง ----------
static void loadSettings() {
  prefs.begin("ctrl", true);
  cfg.tempOff = prefs.getFloat("tOff", cfg.tempOff);
  cfg.tempOn = prefs.getFloat("tOn", cfg.tempOn);
  cfg.humOn = prefs.getFloat("hOn", cfg.humOn);
  cfg.humOff = prefs.getFloat("hOff", cfg.humOff);
  prefs.end();
}

static void saveSettings() {
  prefs.begin("ctrl", false);
  prefs.putFloat("tOff", cfg.tempOff);
  prefs.putFloat("tOn", cfg.tempOn);
  prefs.putFloat("hOn", cfg.humOn);
  prefs.putFloat("hOff", cfg.humOff);
  prefs.end();
}

// ---------- Wi-Fi (ไม่บล็อกการควบคุม) ----------
static String wifiSsid, wifiPass;
static bool apMode = false;
static uint32_t wifiStartMs = 0;
static const char* AP_NAME = "Controller-Setup";
static const char* AP_PASS = "controller1";
static const uint32_t WIFI_GIVEUP_MS = 90000;  // ต่อไม่ได้ 90 วินาที -> เปิด Wi-Fi สำหรับตั้งค่า

static void loadWifi() {
  Preferences p;
  p.begin("wifi", true);
  wifiSsid = p.getString("ssid", "");
  wifiPass = p.getString("pass", "");
  p.end();
}

static void saveWifi(const String& ssid, const String& pass) {
  Preferences p;
  p.begin("wifi", false);
  p.putString("ssid", ssid);
  p.putString("pass", pass);
  p.end();
}

static void startSetupAp() {
  if (apMode) return;
  apMode = true;
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(AP_NAME, AP_PASS);
  Serial.printf("เปิด Wi-Fi ตั้งค่า: %s (รหัส %s) -> http://%s/wifi\n", AP_NAME, AP_PASS,
                WiFi.softAPIP().toString().c_str());
}

static void connectSta() {
  WiFi.mode(apMode ? WIFI_AP_STA : WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(wifiSsid.c_str(), wifiPass.c_str());
}

static void wifiTask() {
  uint32_t now = millis();
  bool connected = (WiFi.status() == WL_CONNECTED);

  if (!connected && !apMode && now - wifiStartMs > WIFI_GIVEUP_MS) startSetupAp();

  if (connected && apMode && wifiSsid.length() > 0) {  // ต่อได้แล้ว ปิด Wi-Fi ตั้งค่า
    apMode = false;
    WiFi.softAPdisconnect(true);
    WiFi.mode(WIFI_STA);
    Serial.printf("ต่อ Wi-Fi ได้แล้ว IP: %s\n", WiFi.localIP().toString().c_str());
  }

  if (!connected && wifiSsid.length() > 0) {
    static uint32_t lastTry = 0;
    if (now - lastTry > 30000) {
      lastTry = now;
      WiFi.reconnect();
    }
  }
}

// ---------- เว็บ ----------
static String num(float v) { return isnan(v) ? String("null") : String(v, 1); }

static String statusJson() {
  String s = "{";
  s += "\"temp\":" + num(curTemp) + ",\"hum\":" + num(curHum);
  s += ",\"fan\":" + String(fanOn ? "true" : "false");
  s += ",\"pump\":" + String(pumpOn ? "true" : "false");
  s += ",\"sensors\":[";
  bool first = true;
  for (uint8_t a = 1; a <= MAX_ADDR; a++) {
    if (!polled[a]) continue;
    if (!first) s += ",";
    first = false;
    s += "{\"addr\":" + String(a) + ",\"ok\":" + String(readings[a].ok ? "true" : "false") +
         ",\"temp\":" + num(readings[a].temp) + ",\"hum\":" + num(readings[a].hum) + "}";
  }
  s += "],\"cfg\":{\"tempOff\":" + num(cfg.tempOff) + ",\"tempOn\":" + num(cfg.tempOn) +
       ",\"humOn\":" + num(cfg.humOn) + ",\"humOff\":" + num(cfg.humOff) + "}}";
  return s;
}

static const char PAGE[] PROGMEM = R"HTML(<!doctype html>
<html lang="th"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>ตู้ควบคุม</title>
<style>
body{font-family:system-ui,sans-serif;max-width:480px;margin:0 auto;padding:16px;background:#f4f6f8;color:#222}
.card{background:#fff;border-radius:12px;padding:16px;margin-bottom:12px;box-shadow:0 1px 3px #0002}
.big{font-size:2.2rem;font-weight:600}.row{display:flex;justify-content:space-between;gap:12px}
.on{color:#0a7d2c;font-weight:600}.off{color:#888}.bad{color:#c0392b}
label{display:block;margin:8px 0 2px;font-size:.9rem}input{width:100%;padding:8px;box-sizing:border-box;font-size:1rem}
button{margin-top:12px;width:100%;padding:12px;font-size:1rem;border:0;border-radius:8px;background:#1a73e8;color:#fff}
small{color:#666}a{color:#1a73e8}
</style></head><body>
<div class="card"><div class="row">
<div>อุณหภูมิ<div class="big" id="t">--</div></div>
<div>ความชื้น<div class="big" id="h">--</div></div></div>
<small>ค่ากลางของเซนเซอร์ที่ตอบ</small></div>
<div class="card"><div class="row"><div>พัดลม: <span id="fan">--</span></div><div>ปั๊ม: <span id="pump">--</span></div></div>
<small id="sens"></small></div>
<form class="card" method="POST" action="/save">
<b>ตั้งค่า</b>
<label>พัดลมเปิดเมื่ออุณหภูมิสูงกว่า (°C)</label><input name="tOn" id="tOn" type="number" step="0.1">
<label>พัดลมปิดเมื่ออุณหภูมิต่ำกว่า (°C)</label><input name="tOff" id="tOff" type="number" step="0.1">
<label>ปั๊มเปิดเมื่อความชื้นต่ำกว่า (%)</label><input name="hOn" id="hOn" type="number" step="0.1">
<label>ปั๊มปิดเมื่อความชื้นสูงกว่า (%)</label><input name="hOff" id="hOff" type="number" step="0.1">
<button type="submit">บันทึก</button></form>
<p><small><a href="/wifi">ตั้งค่า Wi-Fi</a></small></p>
<script>
let filled=false;
async function tick(){
 try{
  const r=await (await fetch('/api/status')).json();
  document.getElementById('t').textContent=r.temp===null?'--':r.temp.toFixed(1)+' °C';
  document.getElementById('h').textContent=r.hum===null?'--':r.hum.toFixed(1)+' %';
  const f=document.getElementById('fan'),p=document.getElementById('pump');
  f.textContent=r.fan?'เปิด':'ปิด';f.className=r.fan?'on':'off';
  p.textContent=r.pump?'เปิด':'ปิด';p.className=r.pump?'on':'off';
  document.getElementById('sens').innerHTML=r.sensors.map(s=>'เซนเซอร์ #'+s.addr+': '+(s.ok?s.temp.toFixed(1)+'°C / '+s.hum.toFixed(1)+'%':'<span class="bad">ไม่ตอบสนอง</span>')).join('<br>');
  if(!filled){for(const k in r.cfg)document.getElementById(k).value=r.cfg[k];filled=true;}
 }catch(e){}
}
tick();setInterval(tick,3000);
</script></body></html>)HTML";

static const char WIFI_PAGE[] PROGMEM = R"HTML(<!doctype html>
<html lang="th"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>ตั้งค่า Wi-Fi</title>
<style>
body{font-family:system-ui,sans-serif;max-width:480px;margin:0 auto;padding:16px;background:#f4f6f8;color:#222}
.card{background:#fff;border-radius:12px;padding:16px;margin-bottom:12px;box-shadow:0 1px 3px #0002}
label{display:block;margin:8px 0 2px;font-size:.9rem}input{width:100%;padding:8px;box-sizing:border-box;font-size:1rem}
button{margin-top:12px;width:100%;padding:12px;font-size:1rem;border:0;border-radius:8px;background:#1a73e8;color:#fff}
</style></head><body>
<form class="card" method="POST" action="/wifi">
<b>ตั้งค่า Wi-Fi</b>
<label>ชื่อ Wi-Fi (SSID)</label><input name="ssid" required maxlength="32">
<label>รหัสผ่าน</label><input name="pass" type="password" maxlength="64">
<button type="submit">บันทึกและรีสตาร์ท</button></form>
<p><a href="/">กลับหน้าหลัก</a></p>
</body></html>)HTML";

static void handleRoot() { server.send_P(200, "text/html; charset=utf-8", PAGE); }
static void handleStatus() { server.send(200, "application/json", statusJson()); }
static void handleWifiPage() { server.send_P(200, "text/html; charset=utf-8", WIFI_PAGE); }

static void handleWifiSave() {
  String ssid = server.arg("ssid");
  String pass = server.arg("pass");
  if (ssid.length() == 0 || ssid.length() > 32 || pass.length() > 64) {
    server.send(400, "text/plain; charset=utf-8", "ชื่อหรือรหัสผ่าน Wi-Fi ไม่ถูกต้อง");
    return;
  }
  saveWifi(ssid, pass);
  server.send(200, "text/plain; charset=utf-8", "บันทึกแล้ว กำลังรีสตาร์ท...");
  delay(800);
  ESP.restart();
}

static void handleSave() {
  float tOn = server.arg("tOn").toFloat();
  float tOff = server.arg("tOff").toFloat();
  float hOn = server.arg("hOn").toFloat();
  float hOff = server.arg("hOff").toFloat();
  bool valid = server.hasArg("tOn") && server.hasArg("tOff") && server.hasArg("hOn") && server.hasArg("hOff") &&
               tOff < tOn && hOn < hOff && tOn < 80 && tOff > -10 && hOn >= 0 && hOff <= 100;
  if (!valid) {
    server.send(400, "text/plain; charset=utf-8", "ค่าไม่ถูกต้อง (ต้อง ปิด < เปิด และอยู่ในช่วงที่สมเหตุสมผล)");
    return;
  }
  cfg.tempOn = tOn;
  cfg.tempOff = tOff;
  cfg.humOn = hOn;
  cfg.humOff = hOff;
  saveSettings();
  server.sendHeader("Location", "/");
  server.send(303);
}

// ---------- จอ LCD 20x4 ----------
static LiquidCrystal_I2C* lcd = nullptr;
static bool lcdOk = false;

static uint8_t findLcdAddress() {
  const uint8_t candidates[] = {0x27, 0x3F};
  for (uint8_t a : candidates) {
    Wire.beginTransmission(a);
    if (Wire.endTransmission() == 0) return a;
  }
  return 0;
}

// พิมพ์ข้อความ 1 บรรทัด เติมช่องว่างให้ครบ 20 ตัว (ลบตัวเก่าที่ค้าง)
static void lcdLine(uint8_t row, const char* text) {
  if (!lcdOk) return;
  char buf[21];
  snprintf(buf, sizeof(buf), "%-20.20s", text);
  lcd->setCursor(0, row);
  lcd->print(buf);
}

// ---------- ปุ่มกด ----------
struct Button {
  int pin;
  const char* name;
  bool stable = false;       // สถานะหลัง debounce (true = กดอยู่)
  bool lastRaw = false;
  uint32_t lastChange = 0;
  uint32_t pressedAt = 0;
  uint32_t lastRepeat = 0;
  bool pressedEvent = false;  // เกิดการกด 1 ครั้ง (อ่านแล้วต้องเคลียร์)
  Button(int p, const char* n) : pin(p), name(n) {}
};

static Button btnSet(PIN_BTN_SET, "Set/Ok");
static Button btnUp(PIN_BTN_UP, "Up/+");
static Button btnDown(PIN_BTN_DOWN, "Down/-");
static Button btnExit(PIN_BTN_EXIT, "Exit");
static Button btnAdd(PIN_BTN_ADD, "Add Device");
static Button* allButtons[] = {&btnSet, &btnUp, &btnDown, &btnExit, &btnAdd};

static void updateButton(Button& b) {
  bool raw = (digitalRead(b.pin) == LOW);  // ต่อลง GND -> กด = LOW
  uint32_t now = millis();
  if (raw != b.lastRaw) {
    b.lastRaw = raw;
    b.lastChange = now;
  }
  if (now - b.lastChange > 30 && raw != b.stable) {  // นิ่งเกิน 30 ms ถึงเชื่อ
    b.stable = raw;
    if (raw) {
      b.pressedEvent = true;
      b.pressedAt = now;
      b.lastRepeat = now;
      // พิมพ์เลข GPIO จริง ใช้ตรวจว่าปุ่มไหนต่อกับขาไหน
      Serial.printf("ปุ่ม %s ถูกกด (GPIO%d)\n", b.name, b.pin);
    }
  }
}

// กดค้างแล้วให้เกิดเหตุการณ์ซ้ำ (ใช้กับ Up/Down ตอนปรับค่า)
static bool repeatEvent(Button& b) {
  if (b.pressedEvent) {
    b.pressedEvent = false;
    return true;
  }
  uint32_t now = millis();
  if (b.stable && now - b.pressedAt > 500 && now - b.lastRepeat > 120) {
    b.lastRepeat = now;
    return true;
  }
  return false;
}

static bool takeEvent(Button& b) {
  bool e = b.pressedEvent;
  b.pressedEvent = false;
  return e;
}

// ---------- เมนูหน้าตู้ ----------
enum UiMode { UI_MAIN, UI_LIVE, UI_EDIT };
static UiMode uiMode = UI_MAIN;
static uint8_t editField = 0;          // 0..3
static Settings editCfg;               // ค่าที่กำลังแก้ (ยังไม่บันทึก)
static uint32_t lastUiActivity = 0;
static uint32_t lastLcdDraw = 0;
static uint32_t editMsgUntil = 0;
static uint32_t apNoticeUntil = 0;
static bool addHandled = false;
static const uint32_t UI_TIMEOUT_MS = 30000;

static float* editPtr(uint8_t f) {
  switch (f) {
    case 0: return &editCfg.tempOff;
    case 1: return &editCfg.tempOn;
    case 2: return &editCfg.humOn;
    default: return &editCfg.humOff;
  }
}

static bool settingsValid(const Settings& s) {
  return s.tempOff < s.tempOn && s.humOn < s.humOff && s.tempOn < 80 && s.tempOff > -10 && s.humOn >= 0 &&
         s.humOff <= 100;
}

static void drawLcd() {
  if (!lcdOk) return;
  char l[40];

  if (millis() < apNoticeUntil) {  // แจ้งเปิด Wi-Fi ตั้งค่า (หลังกด Add Device ค้าง)
    lcdLine(0, "WiFi setup mode");
    snprintf(l, sizeof(l), "SSID:%s", AP_NAME);
    lcdLine(1, l);
    snprintf(l, sizeof(l), "Pass:%s", AP_PASS);
    lcdLine(2, l);
    lcdLine(3, "http://192.168.4.1/wifi");
    return;
  }

  if (uiMode == UI_MAIN) {
    // เหมือนหน้าจอเดิม
    snprintf(l, sizeof(l), "Set T: %.1f-%.1f \xDF" "C", cfg.tempOff, cfg.tempOn);
    lcdLine(0, l);
    snprintf(l, sizeof(l), "Set H: %.1f-%.1f %%", cfg.humOn, cfg.humOff);
    lcdLine(1, l);
    lcdLine(2, pumpOn ? "Pump Status: On" : "Pump Status: Off");
    lcdLine(3, fanOn ? "Fan Status : On" : "Fan Status : Off");
  } else if (uiMode == UI_LIVE) {
    if (isnan(curTemp)) snprintf(l, sizeof(l), "T: --   H: --");
    else snprintf(l, sizeof(l), "T:%.1f\xDF" "C  H:%.1f%%", curTemp, curHum);
    lcdLine(0, l);
    snprintf(l, sizeof(l), "Sensors OK: %d/%d", okCount(), polledCount());
    lcdLine(1, l);
    snprintf(l, sizeof(l), "Fan:%s Pump:%s", fanOn ? "On" : "Off", pumpOn ? "On" : "Off");
    lcdLine(2, l);
    if (WiFi.status() == WL_CONNECTED) lcdLine(3, WiFi.localIP().toString().c_str());
    else if (apMode) lcdLine(3, "AP 192.168.4.1");
    else lcdLine(3, "WiFi: connecting...");
  } else {  // UI_EDIT
    static const char* names[4] = {"FanOff T <", "FanOn  T >", "PumpOn H <", "PumpOff H>"};
    if (millis() < editMsgUntil) {
      lcdLine(0, "Invalid range!");
      lcdLine(1, "Off must be < On");
      lcdLine(2, "");
      lcdLine(3, "");
      return;
    }
    for (uint8_t i = 0; i < 4; i++) {
      snprintf(l, sizeof(l), "%c%-10s %6.1f", i == editField ? '>' : ' ', names[i], *editPtr(i));
      lcdLine(i, l);
    }
  }
}

static void goMain() {
  uiMode = UI_MAIN;
  if (lcdOk) lcd->clear();
  drawLcd();
}

static void handleUi() {
  for (Button* b : allButtons) updateButton(*b);
  uint32_t now = millis();

  // ปุ่ม Add Device (GPIO32) กดค้าง 3 วินาที -> เปิด Wi-Fi สำหรับตั้งค่า (ไม่ลบ Wi-Fi เดิม ไม่รีสตาร์ท)
  if (!btnAdd.stable) addHandled = false;
  if (btnAdd.stable && !addHandled && now - btnAdd.pressedAt > 3000) {
    addHandled = true;
    startSetupAp();
    apNoticeUntil = now + 15000;
    if (lcdOk) lcd->clear();
    lastLcdDraw = 0;
  }
  takeEvent(btnAdd);

  bool any = false;
  if (uiMode == UI_MAIN || uiMode == UI_LIVE) {
    if (takeEvent(btnUp) || takeEvent(btnDown)) {  // สลับหน้าหลัก <-> หน้าค่าสด
      uiMode = (uiMode == UI_MAIN) ? UI_LIVE : UI_MAIN;
      if (lcdOk) lcd->clear();
      drawLcd();
      any = true;
    }
    if (takeEvent(btnSet)) {  // เข้าโหมดแก้ไขค่า
      editCfg = cfg;
      editField = 0;
      uiMode = UI_EDIT;
      editMsgUntil = 0;
      if (lcdOk) lcd->clear();
      drawLcd();
      any = true;
    }
    takeEvent(btnExit);
  } else {  // UI_EDIT
    if (repeatEvent(btnUp)) {
      *editPtr(editField) += 0.5f;
      any = true;
    }
    if (repeatEvent(btnDown)) {
      *editPtr(editField) -= 0.5f;
      any = true;
    }
    if (takeEvent(btnSet)) {  // ไปช่องถัดไป ช่องสุดท้าย = บันทึก
      any = true;
      if (editField < 3) {
        editField++;
      } else if (settingsValid(editCfg)) {
        cfg = editCfg;
        saveSettings();
        goMain();
      } else {
        editMsgUntil = now + 2000;
      }
    }
    if (takeEvent(btnExit)) {  // ยกเลิก ไม่บันทึก
      goMain();
      any = true;
    }
    if (now - lastUiActivity > UI_TIMEOUT_MS) goMain();  // เงียบเกิน 30 วิ -> กลับหน้าหลัก
  }

  if (any) {
    lastUiActivity = now;
    lastLcdDraw = 0;  // บังคับวาดใหม่ทันที
  }
  if (now - lastLcdDraw > 500) {
    lastLcdDraw = now;
    drawLcd();
  }
}

// ---------- setup / loop ----------
void setup() {
  // ตั้งรีเลย์เป็น "ปิด" ก่อนเสมอ (ไฟดับแล้วกลับมาก็เริ่มจากปิด)
  pinMode(PIN_FAN, OUTPUT);
  pinMode(PIN_PUMP, OUTPUT);
  applyRelays();

  Serial.begin(115200);
  Serial2.begin(9600, SERIAL_8N1, PIN_RS485_RX, PIN_RS485_TX);
  loadSettings();

  for (Button* b : allButtons) pinMode(b->pin, INPUT_PULLUP);

  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);
  uint8_t lcdAddr = findLcdAddress();
  if (lcdAddr) {
    lcd = new LiquidCrystal_I2C(lcdAddr, 20, 4);
    lcd->init();
    lcd->backlight();
    lcdOk = true;
    lcdLine(0, "Controller starting");
    lcdLine(1, "Scanning sensors...");
  } else {
    Serial.println("ไม่พบจอ LCD (I2C 0x27/0x3F)");
  }

  scanSensors();

  // Wi-Fi: ไม่รอ ไม่บล็อก การควบคุมเริ่มทันทีใน loop()
  loadWifi();
  wifiStartMs = millis();
  if (wifiSsid.length() == 0) {
    startSetupAp();  // ยังไม่เคยตั้ง Wi-Fi -> เปิด Wi-Fi ตั้งค่าเลย
  } else {
    connectSta();
  }

  server.on("/", HTTP_GET, handleRoot);
  server.on("/api/status", HTTP_GET, handleStatus);
  server.on("/save", HTTP_POST, handleSave);
  server.on("/wifi", HTTP_GET, handleWifiPage);
  server.on("/wifi", HTTP_POST, handleWifiSave);
  server.begin();
  goMain();
}

void loop() {
  server.handleClient();
  handleUi();
  wifiTask();

  static uint32_t lastPoll = 0;
  if (millis() - lastPoll >= POLL_INTERVAL_MS || lastPoll == 0) {
    lastPoll = millis();
    pollSensors();
    control();
    Serial.printf("T=%.1f H=%.1f fan=%d pump=%d sensors=%d/%d\n", curTemp, curHum, fanOn, pumpOn, okCount(),
                  polledCount());
  }
}
