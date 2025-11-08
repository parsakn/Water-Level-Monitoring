#include <ESP8266WiFi.h>
#include <PubSubClient.h>
#include <time.h>

// --------- USER CONFIG ---------
const char* WIFI_SSID = "PC24";
const char* WIFI_PASS = "#_?!&%$P3@3y$4@0R7vIN?!#_&%$";

const char* MQTT_HOST = "node.lilms.top";
const uint16_t MQTT_PORT = 1883;

const char* DEVICE_ID = "tank-01";
// تاپیک‌ها
String TOPIC_LAST_ONLINE = "factory/ultra/v1/" + String(DEVICE_ID) + "/last_online";
String TOPIC_META        = "factory/ultra/v1/" + String(DEVICE_ID) + "/meta";
String TOPIC_DATA        = "factory/ultra/v1/" + String(DEVICE_ID) + "/data";

// سنسور (JSN-SR04T چهار پین)
const uint8_t PIN_TRIG = D5; // GPIO14
const uint8_t PIN_ECHO = D6; // GPIO12 (حتماً تقسیم مقاومتی 5V->3.3V)

// --- منطق جدید تک-نمونه‌ای مثل کد دوم ---
const unsigned long ECHO_TIMEOUT_US = 30000UL; // ~5m
// تبدیل کلاسیک: distance_cm = (duration_us/2) / 29.1
// (29.1µs برای هر سانتی‌متر رفت‌وبرگشت)

const uint32_t PUBLISH_INTERVAL_MS = 5000; // هر 5 ثانیه
// --------- END USER CONFIG ---------

WiFiClient espClient;
PubSubClient mqtt(espClient);
unsigned long lastPublish = 0;
unsigned long seq = 0;
char macStr[18];

// ---- NTP: ایران (UTC+3:30، بدون DST) ----
const long GMT_OFFSET_SEC = 3 * 3600 + 1800; // 3h30m = 12600
const int  DST_OFFSET_SEC = 0;               // ایران فعلاً DST ندارد
const char* NTP1 = "pool.ntp.org";
const char* NTP2 = "time.nist.gov";

void connectWiFi() {
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
  }
}

void setupTime() {
  configTime(GMT_OFFSET_SEC, DST_OFFSET_SEC, NTP1, NTP2);
  for (int i = 0; i < 20; i++) {
    time_t now = time(nullptr);
    if (now > 1700000000) break;
    delay(500);
  }
}

String nowIranStr() {
  time_t now = time(nullptr);
  struct tm *tm_local = localtime(&now); // با offset ایران
  if (!tm_local) return String("1970-01-01 00:00:00 IRST");

  char buf[32];
  snprintf(buf, sizeof(buf), "%04d-%02d-%02d %02d:%02d:%02d IRST",
           tm_local->tm_year + 1900,
           tm_local->tm_mon + 1,
           tm_local->tm_mday,
           tm_local->tm_hour,
           tm_local->tm_min,
           tm_local->tm_sec);
  return String(buf);
}

String nowIranStrNoTZ() {
  time_t now = time(nullptr);
  struct tm *tm_local = localtime(&now);
  if (!tm_local) return String("1970-01-01 00:00:00");
  char buf[20];
  snprintf(buf, sizeof(buf), "%04d-%02d-%02d %02d:%02d:%02d",
           tm_local->tm_year + 1900,
           tm_local->tm_mon + 1,
           tm_local->tm_mday,
           tm_local->tm_hour,
           tm_local->tm_min,
           tm_local->tm_sec);
  return String(buf);
}

void getMacString() {
  uint8 mac[6];
  WiFi.macAddress(mac);
  snprintf(macStr, sizeof(macStr), "%02X:%02X:%02X:%02X:%02X:%02X",
           mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
}

void connectMQTT() {
  mqtt.setServer(MQTT_HOST, MQTT_PORT);
  while (!mqtt.connected()) {
    if (mqtt.connect(("esp8266-" + String(DEVICE_ID)).c_str())) {
      // انتشار last_online (retained)
      String when = nowIranStr();
      mqtt.publish(TOPIC_LAST_ONLINE.c_str(), when.c_str(), true);

      // انتشار meta (retained)
      char meta[256];
      snprintf(meta, sizeof(meta),
        "{\"id\":\"%s\",\"model\":\"ESP8266-NodeMCU\",\"sensor\":\"JSN-SR04T\","
        "\"fw\":\"1.0.0\",\"mac\":\"%s\",\"units\":{\"distance\":\"cm\"},"
        "\"limits\":{\"blind_zone_cm\":25,\"max_range_cm\":600},\"schema\":\"v1\"}",
        DEVICE_ID, macStr);
      mqtt.publish(TOPIC_META.c_str(), meta, true);
    } else {
      delay(1000);
    }
  }
}

// ---------- منطق جدید اندازه‌گیری ----------
float readDistanceCm() {
  // مطمئن شو تریگر لحظه‌ای LOW است
  digitalWrite(PIN_TRIG, LOW);
  delayMicroseconds(3);

  // پالس 10µs HIGH
  digitalWrite(PIN_TRIG, HIGH);
  delayMicroseconds(10);
  digitalWrite(PIN_TRIG, LOW);

  // اندازه‌گیری پهنای پالس ECHO
  unsigned long duration = pulseIn(PIN_ECHO, HIGH, ECHO_TIMEOUT_US);

  if (duration == 0) {
    // تایم‌اوت = خارج از برد/اکوی نامعتبر
    return -1.0f;
  }

  // تبدیل میکروثانیه به سانتی‌متر
  float distanceCm = (duration / 2.0f) / 29.1f;
  return distanceCm;
}
// -----------------------------------------

void setup() {
  pinMode(PIN_TRIG, OUTPUT);
  pinMode(PIN_ECHO, INPUT);
  digitalWrite(PIN_TRIG, LOW);

  connectWiFi();
  getMacString();
  setupTime();
  connectMQTT();
}

void loop() {
  if (WiFi.status() != WL_CONNECTED) connectWiFi();
  if (!mqtt.connected()) connectMQTT();
  mqtt.loop();

  unsigned long nowMs = millis();
  if (nowMs - lastPublish >= PUBLISH_INTERVAL_MS) {
    lastPublish = nowMs;
    seq++;

    float cm = readDistanceCm();
    long rssi = WiFi.RSSI();

    char payload[192];
    if (cm < 0.0f) {
      snprintf(payload, sizeof(payload),
        "{\"ok\":false,\"seq\":%lu,\"ts_irst\":\"%s\",\"error\":\"timeout\",\"rssi\":%ld}",
        seq, nowIranStrNoTZ().c_str(), rssi);
    } else {
      float m = cm / 100.0f;
      snprintf(payload, sizeof(payload),
        "{\"ok\":true,\"seq\":%lu,\"ts_irst\":\"%s\",\"distance_cm\":%.1f,"
        "\"distance_m\":%.3f,\"samples\":1,\"method\":\"single\",\"rssi\":%ld}",
        seq, nowIranStrNoTZ().c_str(), cm, m, rssi);
    }

    // داده هر 5 ثانیه (بدون retain)
    mqtt.publish(TOPIC_DATA.c_str(), payload, false);
  }
}
