#include <Arduino.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <ESP8266WiFi.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>

// -------------------- User Config --------------------

const char* WIFI_SSID = "PC24";
const char* WIFI_PASS = "#_?!&%$P3@3y$4@0R7vIN?!#_&%$";
// MQTT broker
#define MQTT_HOST   "node.lilms.top"
#define MQTT_PORT   1883

// Topic that sensor publishes every 5 seconds
#define TOPIC_DATA  "factory/ultra/v1/tank-01/data"

// Most common I2C backpack addresses are 0x27 or 0x3F.
// If you see nothing on screen, try changing 0x27 -> 0x3F.
#define LCD_ADDR    0x27

// 16 columns, 2 rows
LiquidCrystal_I2C lcd(LCD_ADDR, 16, 2);
// -----------------------------------------------------

WiFiClient esp;
PubSubClient mqtt(esp);

// small helpers
void lcdClearRow(uint8_t row) {
  lcd.setCursor(0, row);
  lcd.print("                "); // 16 spaces
}

String hhmmssFromTs(const char* ts) {
  // expected: "YYYY-MM-DD HH:MM:SS"
  // if format is different, try to return last 8 chars
  if (!ts) return String("");
  String s(ts);
  if (s.length() >= 19) return s.substring(11, 19);
  if (s.length() >= 8)  return s.substring(s.length() - 8);
  return s;
}

void showOnLCD(const char* distStr, const char* timeStr) {
  // First line
  lcd.setCursor(0, 0);
  lcd.print("                ");
  lcd.setCursor(0, 0);
  lcd.print(distStr);

  // Second line
  lcd.setCursor(0, 1);
  lcd.print("                ");
  lcd.setCursor(0, 1);
  lcd.print(timeStr);
}

void onMqtt(char* topic, byte* payload, unsigned int len) {
  // parse JSON payload
  StaticJsonDocument<256> doc;
  DeserializationError err = deserializeJson(doc, payload, len);
  if (err) {
    showOnLCD("Parse error     ", "                ");
    return;
  }

  bool ok = doc["ok"] | false;
  const char* ts = doc["ts_irst"] | "";

  if (!ok) {
    String t = hhmmssFromTs(ts);
    showOnLCD("No data         ", t.c_str());
    return;
  }

  // read distance (cm)
  float cm = doc["distance_cm"] | NAN;
  char line1[17];
  if (isnan(cm)) {
    snprintf(line1, sizeof(line1), "Dist: --.-cm   ");
  } else {
    // "Dist: 87.6cm" → ensure up to 16 chars
    snprintf(line1, sizeof(line1), "Dist:%6.1fcm   ", cm);
  }

  String t = hhmmssFromTs(ts);
  char line2[17];
  snprintf(line2, sizeof(line2), "%-16s", t.c_str());

  showOnLCD(line1, line2);
}

void wifiConnect() {
  // Initialize I2C on ESP8266 pins: SDA=D2 (GPIO4), SCL=D1 (GPIO5)
  Wire.begin(D2, D1);

  // LCD init & hello
  lcd.init();
  lcd.backlight();
  lcdClearRow(0);
  lcdClearRow(1);
  lcd.setCursor(0, 0);
  lcd.print("Connecting WiFi");
  lcd.setCursor(0, 1);
  lcd.print("Please wait... ");

  // WiFi station connect
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  while (WiFi.status() != WL_CONNECTED) {
    delay(300);
  }

  showOnLCD("WiFi connected  ", "                ");
}

void mqttConnect() {
  mqtt.setServer(MQTT_HOST, MQTT_PORT);
  mqtt.setCallback(onMqtt);

  lcd.setCursor(0, 0);
  lcd.print("Connecting MQTT ");
  lcd.setCursor(0, 1);
  lcd.print("                ");

  while (!mqtt.connected()) {
    if (mqtt.connect("lcd-panel-01")) {
      mqtt.subscribe(TOPIC_DATA);
      showOnLCD("Waiting data... ", "                ");
    } else {
      delay(1000);
    }
  }
}

void setup() {
  wifiConnect();
  mqttConnect();
}

void loop() {
  if (WiFi.status() != WL_CONNECTED) {
    wifiConnect();
    mqttConnect();
  }
  if (!mqtt.connected()) {
    mqttConnect();
  }
  mqtt.loop();
}
