#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClient.h>
#include <NTPClient.h>
#include <WiFiUdp.h>
#include <U8g2lib.h>
#include <ArduinoJson.h>
#include <HTTPClient.h>

// ========== 用户配置 ==========
const char* weatherHost = "api.seniverse.com";
const int   weatherPort = 443;
String weatherApiKey = "YOURKEYHERE";
String weatherLocation = "YOURLOCATIONHERE";
String weatherUnit = "c";

const char* ssid     = "SSID";
const char* password = "PASSWORD";

const char* aida64_ip   = "192.168.x.x";  // 你的 PC IP
const int   aida64_port = 443;             // 你的端口

// I²C 引脚
#define I2C_SDA 8
#define I2C_SCL 9

// 时区偏移（秒），东八区
const long utcOffset = 28800;

// ========== 创建对象 ==========
U8G2_SSD1306_128X64_NONAME_F_SW_I2C u8g2(U8G2_R0, I2C_SCL, I2C_SDA, U8X8_PIN_NONE);
WiFiUDP ntpUDP;
NTPClient timeClient(ntpUDP, "pool.ntp.org", utcOffset, 60000);
WiFiClient sseClient;

// 全局数据
String currentTime = "--:--:--";
String cpuTemp     = "-- C";
String gpuTemp     = "-- C";
String memUsage    = "-- %";
String diskCUsage  = "--";
String diskDUsage  = "--";
String smartStatus = "--";
String weatherCity = "--";
String weatherText = "--";
String weatherTemp = "--";

// SSE 超时控制
unsigned long lastSSEData = 0;
// 天气刷新间隔（5 分钟）
unsigned long lastWeatherUpdate = 0;
const unsigned long weatherInterval = 300000;

// ========== 函数声明 ==========
void connectWiFi();
void connectSSE();
void handleSSE();
void updateWeather();
void updateDisplay();

void setup() {
  Serial.begin(115200);
  delay(100);
  Serial.println("\n=================================");
  Serial.println("  AIDA64 + 天气 副屏监控");
  Serial.println("=================================");

  u8g2.begin();
  u8g2.clearBuffer();
  u8g2.enableUTF8Print();
  u8g2.setFont(u8g2_font_boutique_bitmap_9x9_t_gb2312);
  const char* msg = "少女祈祷中...";
  int w = u8g2.getUTF8Width(msg);
  int x = (128 - w) / 2;
  int y = 37;
  u8g2.drawUTF8(x, y, msg);
  u8g2.sendBuffer();

  connectWiFi();

  timeClient.begin();
  timeClient.update();
  currentTime = timeClient.getFormattedTime();

  connectSSE();

  // 立即获取一次天气
  updateWeather();
  lastWeatherUpdate = millis();

  Serial.println("初始化完成，开始监控...\n");
}

void loop() {
  handleSSE();

  // SSE 超时重连
  if (millis() - lastSSEData > 10000) {
    Serial.println("SSE 超时，重连...");
    sseClient.stop();
    connectSSE();
  }

  // NTP 时间
  timeClient.update();
  currentTime = timeClient.getFormattedTime().substring(0, 5);

  // 定时更新天气（10 分钟）
  if (millis() - lastWeatherUpdate > weatherInterval) {
    updateWeather();
    lastWeatherUpdate = millis();
  }

  updateDisplay();
  delay(1000);
}

void connectWiFi() {
  Serial.print("连接 WiFi: ");
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nIP: " + WiFi.localIP().toString());
}

void connectSSE() {
  if (sseClient.connected()) sseClient.stop();
  Serial.print("连接 SSE... ");
  if (!sseClient.connect(aida64_ip, aida64_port)) {
    Serial.println("失败");
    lastSSEData = millis();
    return;
  }
  sseClient.println("GET /sse HTTP/1.1");
  sseClient.print("Host: "); sseClient.println(aida64_ip);
  sseClient.println("Accept: text/event-stream");
  sseClient.println("Cache-Control: no-cache");
  sseClient.println("Connection: keep-alive");
  sseClient.println();
  Serial.println("成功");
  lastSSEData = millis();
}

void handleSSE() {
  if (!sseClient.connected()) {
    connectSSE();
    return;
  }
  while (sseClient.available()) {
    String line = sseClient.readStringUntil('\n');
    line.trim();
    if (line.startsWith("data: ")) {
      String payload = line.substring(6);
      while (payload.length() > 0) {
        int endPos = payload.indexOf("{|}");
        String item = (endPos == -1) ? payload : payload.substring(0, endPos);
        int sep = item.indexOf('|');
        if (sep != -1) {
          String id = item.substring(0, sep);
          String value = item.substring(sep + 1);
          if (id == "Simple1") {
            cpuTemp = value + "°C";
          }
          else if (id == "Simple2") {
            gpuTemp = value + "°C";
          }
          else if (id == "Simple3") {
            memUsage = value + "%";
          }
          else if (id == "Simple4") {
            diskCUsage = value + "%";
          }
          else if (id == "Simple5") {
            diskDUsage = value + "%";
          }
          else if (id == "Simple6") {
            smartStatus = value;
          }
        }
        if (endPos == -1) break;
        payload = payload.substring(endPos + 3);
      }
      lastSSEData = millis();
    }
  }
}

void updateWeather() {
  Serial.println("[Weather] Updating...");

  WiFiClientSecure client;
  client.setInsecure();

  if (!client.connect(weatherHost, weatherPort)) {
    Serial.println("[Weather] Connection failed");
    weatherCity = "Err";
    weatherText = "Conn";
    weatherTemp = "Fail";
    return;
  }

  String url = "/v3/weather/now.json?key=" + String(weatherApiKey) +
               "&location=" + String(weatherLocation) +
               "&language=zh-Hans&unit=c";
  String request = "GET " + url + " HTTP/1.1\r\n" +
                   "Host: " + String(weatherHost) + "\r\n" +
                   "Connection: close\r\n\r\n";
  client.print(request);

  // Read full response
  String response;
  unsigned long start = millis();
  while (client.connected() || client.available()) {
    if (client.available()) {
      response += (char)client.read();
    }
    if (millis() - start > 5000) break;
  }
  client.stop();

  // Extract JSON body
  int bodyStart = response.indexOf("\r\n\r\n");
  String json;
  if (bodyStart != -1) {
    json = response.substring(bodyStart + 4);
    json.trim();
  } else {
    json = response;
  }

  Serial.print("[Weather] JSON: ");
  Serial.println(json);

  // Parse JSON
  DynamicJsonDocument doc(2048);
  DeserializationError error = deserializeJson(doc, json);
  if (error) {
    Serial.print("[Weather] JSON parse error: ");
    Serial.println(error.c_str());
    weatherCity = "JSON";
    weatherText = "Parse";
    weatherTemp = "Err";
    return;
  }

  JsonArray results = doc["results"];
  if (!results || results.size() == 0) {
    Serial.println("[Weather] No results");
    weatherCity = "No";
    weatherText = "Data";
    weatherTemp = "";
    return;
  }

  JsonObject now = results[0]["now"];
  JsonObject location = results[0]["location"];
  String city = location["name"].as<String>();
  String text = now["text"].as<String>();
  String temp = now["temperature"].as<String>();

  if (city.length() > 0 && text.length() > 0 && temp.length() > 0) {
    weatherCity = city;
    weatherText = text;
    weatherTemp = temp + "°C";
    Serial.printf("[Weather] Success: %s %s %s\n", city.c_str(), text.c_str(), temp.c_str());
  } else {
    Serial.println("[Weather] Missing fields");
    weatherCity = "Field";
    weatherText = "Miss";
    weatherTemp = "";
  }
}

void updateDisplay() {
  // ====== 串口输出 ======
  Serial.println("======== Detection ========");
  Serial.println(currentTime);
  Serial.println(cpuTemp);
  Serial.println(gpuTemp);
  Serial.println(memUsage);
  Serial.print("天气: ");
  Serial.print(weatherCity);
  Serial.print(" ");
  Serial.print(weatherText);
  Serial.print(" ");
  Serial.println(weatherTemp);
  Serial.println("==========================\n");

  //OLED 显示
  u8g2.clearBuffer();

  // 时间
  u8g2.setFont(u8g2_font_10x20_tf);
  u8g2.setCursor(0, 18);
  u8g2.print(currentTime);
  u8g2.drawHLine(0, 25, 128); // 绘制分界线

  // 硬件信息
  u8g2.setFont(u8g2_font_6x10_tf);
  u8g2.drawUTF8(0, 37, cpuTemp.c_str());
  u8g2.drawUTF8(0, 49, gpuTemp.c_str());
  u8g2.setCursor(0, 61);
  u8g2.print(memUsage);
  u8g2.drawUTF8(64, 37, diskCUsage.c_str());
  u8g2.drawUTF8(64, 49, diskDUsage.c_str());
  u8g2.setCursor(64, 61);
  u8g2.print(smartStatus);


  // 天气
  u8g2.setFont(u8g2_font_boutique_bitmap_9x9_t_gb2312);
  u8g2.setCursor(64, 10);
  u8g2.print("今日天气：");
  u8g2.setCursor(92, 21);
  u8g2.print(weatherText);
  u8g2.setFont(u8g2_font_6x10_tf);
  u8g2.drawUTF8(64, 23, weatherTemp.c_str());

  u8g2.sendBuffer();
}