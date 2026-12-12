#include "mqtt_link.h"

#include <Preferences.h>
#include <mqtt_client.h>

#include <deque>
#include <mutex>

#include "wifi_service.h"

namespace mqtt_link {

namespace {

const char kBase[] = "gl/gh1/";
const size_t kMaxQueued = 20;       // ข้อความเข้าที่ค้างรอลูปหลักได้ (เต็มแล้วทิ้งของเก่า)
const size_t kMaxPayload = 2048;    // เกินนี้ถือว่าผิดปกติ ทิ้ง

esp_mqtt_client_handle_t client_ = nullptr;
volatile bool connected_ = false;
volatile bool disconnected_ = false;
std::mutex lock_;

struct Incoming { std::string topic, payload; };
std::deque<Incoming> inbox_;
std::string assembling_;   // ข้อความที่ถูกแบ่งเป็นหลายชิ้นระหว่างรับ
std::string assemblingTopic_;

void onEvent(void*, esp_event_base_t, int32_t id, void* data) {
  auto* e = static_cast<esp_mqtt_event_handle_t>(data);
  switch ((esp_mqtt_event_id_t)id) {
    case MQTT_EVENT_CONNECTED:
      esp_mqtt_client_subscribe(client_, "gl/gh1/command", 1);
      esp_mqtt_client_subscribe(client_, "gl/gh1/config", 1);
      esp_mqtt_client_subscribe(client_, "gl/gh1/server", 1);
      connected_ = true;
      break;
    case MQTT_EVENT_DISCONNECTED:
      if (connected_) disconnected_ = true;
      connected_ = false;
      break;
    case MQTT_EVENT_DATA: {
      if (e->current_data_offset == 0) {
        assembling_.clear();
        assemblingTopic_.assign(e->topic, e->topic_len);
      }
      if (assembling_.size() + e->data_len > kMaxPayload) { assembling_.clear(); break; }
      assembling_.append(e->data, e->data_len);
      if (assembling_.size() == (size_t)e->total_data_len) {
        std::string topic = assemblingTopic_.size() > sizeof(kBase) - 1 ? assemblingTopic_.substr(sizeof(kBase) - 1) : "";
        std::lock_guard<std::mutex> guard(lock_);
        if (inbox_.size() >= kMaxQueued) inbox_.pop_front();
        inbox_.push_back({topic, assembling_});
        assembling_.clear();
      }
      break;
    }
    default:
      break;
  }
}

class Link : public gl::Transport {
 public:
  bool connected() override { return connected_; }
  void publish(const char* topic, const std::string& payload, bool retain) override {
    if (!client_ || !connected_) return;  // ยังไม่ต่อ: ทิ้ง (ของที่ต้องเก็บอยู่ในคิวของ Cabinet อยู่แล้ว)
    std::string full = std::string(kBase) + topic;
    esp_mqtt_client_publish(client_, full.c_str(), payload.c_str(), payload.size(), 1, retain ? 1 : 0);
  }
};
Link link_;
Broker broker_;

}  // namespace

Broker loadBroker() {
  Preferences prefs;
  prefs.begin("mqtt", true);
  Broker b = {prefs.getString("host", ""), prefs.getUShort("port", 1883), prefs.getString("user", ""),
              prefs.getString("pass", "")};
  prefs.end();
  return b;
}

bool saveBroker(const Broker& b) {
  if (b.host.length() > 64 || b.user.length() > 32 || b.password.length() > 64 || b.port == 0) return false;
  for (size_t i = 0; i < b.host.length(); i++) {
    char c = b.host[i];
    if (!(isalnum(c) || c == '.' || c == '-')) return false;  // ที่อยู่เครื่อง/IP เท่านั้น
  }
  Preferences prefs;
  prefs.begin("mqtt", false);
  prefs.putString("host", b.host);
  prefs.putUShort("port", b.port);
  prefs.putString("user", b.user);
  prefs.putString("pass", b.password);
  prefs.end();
  return true;
}

void begin() {
  broker_ = loadBroker();
  if (broker_.host.length() == 0) return;
  // esp-mqtt ของ Arduino-ESP32 รุ่นนี้ (IDF 4.4) ใช้โครงสร้างค่าตั้งแบบแบน
  esp_mqtt_client_config_t cfg = {};
  cfg.host = broker_.host.c_str();
  cfg.port = broker_.port;
  cfg.transport = MQTT_TRANSPORT_OVER_TCP;
  cfg.username = broker_.user.length() ? broker_.user.c_str() : nullptr;
  cfg.password = broker_.password.length() ? broker_.password.c_str() : nullptr;
  cfg.client_id = "cabinet-gh1";
  cfg.keepalive = 15;
  cfg.reconnect_timeout_ms = 5000;
  cfg.buffer_size = 2048;
  client_ = esp_mqtt_client_init(&cfg);
  if (!client_) return;
  esp_mqtt_client_register_event(client_, MQTT_EVENT_ANY, onEvent, nullptr);
  esp_mqtt_client_start(client_);  // ต่อเองเมื่อมีเครือข่าย และต่อใหม่เมื่อหลุด
}

bool isConfigured() { return client_ != nullptr; }
bool isConnected() { return connected_; }
gl::Transport* transport() { return &link_; }

bool takeMessage(std::string& topic, std::string& payload) {
  std::lock_guard<std::mutex> guard(lock_);
  bool has = !inbox_.empty();
  if (has) {
    topic = inbox_.front().topic;
    payload = inbox_.front().payload;
    inbox_.pop_front();
  }
  return has;
}

bool takeDisconnect() {
  bool was = disconnected_;
  disconnected_ = false;
  return was;
}

}  // namespace mqtt_link
