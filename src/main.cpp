#include <Wire.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <PubSubClient.h>
#include <DHT.h>
#include <ArduinoJson.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

// --- CẤU HÌNH OLED ---
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);

// --- CẤU HÌNH PHẦN CỨNG ---
#define DHTPIN 4
#define DHTTYPE DHT22
#define GAS_ANALOG_PIN 34 // Chân AO của cảm biến Gas (MQ2)
#define LED_GREEN_PIN 18  // Đèn Xanh
#define LED_RED_PIN 19    // Đèn Đỏ
#define BUZZER_PIN 23     // Còi báo động

// --- NGƯỠNG CẢNH BÁO LOCAL ---
#define TEMP_LIMIT 35
#define HUM_LIMIT 80
#define GAS_LIMIT 2000

float temp_limit = TEMP_LIMIT;
float hum_limit = HUM_LIMIT;
int gas_limit = GAS_LIMIT;

// --- CẤU HÌNH MQTT CLOUD (HIVEMQ) ---
#define DEVICE_ID "device_001"
const char *mqtt_server = "79031c00a6a4450897ddfa300bdd4f3d.s1.eu.hivemq.cloud";
const int mqtt_port = 8883; // Cổng SSL bảo mật
const char *mqtt_user = "esp32_user";
const char *mqtt_pass = "12345678aA";

char topic_telemetry[80];
char topic_command[80];

// --- KHỞI TẠO ĐỐI TƯỢNG ---
DHT dht(DHTPIN, DHTTYPE);
WiFiClientSecure espClient;
PubSubClient client(espClient);

String greenLedMode = "AUTO";
String redLedMode = "AUTO";
String buzzerMode = "AUTO";

bool greenLedState = false;
bool redLedState = false;
bool buzzerState = false;
bool lastAlertState = false;

unsigned long lastMsgTime = 0;
const unsigned long interval = 3000; // Định kỳ 3 giây

// --- KẾT NỐI WIFI TRÊN WOKWI (ĐÃ BỔ SUNG CẤU HÌNH DNS FIX LỖI) ---
void setup_wifi()
{
  display.clearDisplay();
  display.setCursor(0, 0);
  display.println("DANG KET NOI WIFI...");
  display.println("SSID: Wokwi-GUEST");
  display.display();

  Serial.print("Connecting to Wokwi-GUEST");
  WiFi.mode(WIFI_STA);
  WiFi.begin("Wokwi-GUEST", "");

  int attempts = 0;
  while (WiFi.status() != WL_CONNECTED && attempts < 20)
  {
    delay(500);
    Serial.print(".");
    attempts++;
  }

  if (WiFi.status() == WL_CONNECTED)
  {
    // Cấu hình Google DNS để sửa lỗi DNS Failed khi phân giải HiveMQ Cloud
    IPAddress primaryDNS(8, 8, 8, 8);
    IPAddress secondaryDNS(8, 8, 4, 4);
    WiFi.config(WiFi.localIP(), WiFi.gatewayIP(), WiFi.subnetMask(), primaryDNS, secondaryDNS);

    Serial.println("\nWiFi Connected!");
    Serial.print("IP address: ");
    Serial.println(WiFi.localIP());

    display.clearDisplay();
    display.setCursor(0, 0);
    display.println("WIFI CONNECTED!");
    display.print("IP: ");
    display.println(WiFi.localIP());
    display.display();
    delay(1500);
  }
  else
  {
    Serial.println("\nWiFi Connection Failed!");
    display.clearDisplay();
    display.setCursor(0, 0);
    display.println("WIFI FAILED!");
    display.display();
  }
}

// --- HÀM XỬ LÝ LỆNH TỪ APP DESKTOP - NHẬN JSON ---
void callback(char *topic, byte *payload, unsigned int length)
{
  JsonDocument doc;
  DeserializationError error = deserializeJson(doc, payload, length);

  if (error)
  {
    Serial.print("Loi giai ma JSON: ");
    Serial.println(error.c_str());
    return;
  }

  const char *type = doc["type"];
  if (type != nullptr && strcmp(type, "config") == 0)
  {
    temp_limit = doc["threshold_temp"] | temp_limit;
    hum_limit = doc["threshold_humidity"] | hum_limit;
    gas_limit = doc["threshold_gas"] | gas_limit;

    Serial.print("Config MQTT nhan duoc: Nhiet do: "); Serial.print(temp_limit);
    Serial.print(" C | Do am: "); Serial.print(hum_limit);
    Serial.print(" % | Gas: "); Serial.println(gas_limit);
    return;
  }

  if (type != nullptr && strcmp(type, "actuator_control") == 0)
  {
    const char *target = doc["target"] | "";
    const char *mode = doc["mode"] | "AUTO";

    if (strcmp(target, "green_led") == 0)
    {
      greenLedMode = mode;
      Serial.printf("Nhan lenh LED Xanh -> %s\n", greenLedMode.c_str());
    }
    else if (strcmp(target, "red_led") == 0)
    {
      redLedMode = mode;
      Serial.printf("Nhan lenh LED Do -> %s\n", redLedMode.c_str());
    }
    else if (strcmp(target, "buzzer") == 0)
    {
      buzzerMode = mode;
      Serial.printf("Nhan lenh Buzzer -> %s\n", buzzerMode.c_str());
    }
    else
    {
      Serial.printf("Lenh actuator khong hop le: %s\n", target);
      return;
    }

    auto applyActuator = [&](const String &modeValue, int pin, bool autoOn, bool isTone)
    {
      if (modeValue == "ON")
      {
        if (isTone)
          tone(pin, 1000);
        else
          digitalWrite(pin, HIGH);
        return true;
      }
      if (modeValue == "OFF")
      {
        if (isTone)
          noTone(pin);
        else
          digitalWrite(pin, LOW);
        return false;
      }

      if (modeValue == "AUTO")
      {
        if (autoOn)
        {
          if (isTone)
            tone(pin, 1000);
          else
            digitalWrite(pin, HIGH);
          return true;
        }
        if (isTone)
          noTone(pin);
        else
          digitalWrite(pin, LOW);
        return false;
      }

      return false;
    };

    bool gasAlert = false;
    if (doc["gas_alert"].is<bool>())
    {
      gasAlert = doc["gas_alert"] | false;
    }

    applyActuator(greenLedMode, LED_GREEN_PIN, !gasAlert && !lastAlertState, false);
    applyActuator(redLedMode, LED_RED_PIN, gasAlert || lastAlertState, false);
    applyActuator(buzzerMode, BUZZER_PIN, gasAlert || lastAlertState, true);

    greenLedState = digitalRead(LED_GREEN_PIN);
    redLedState = digitalRead(LED_RED_PIN);
    buzzerState = (redLedMode == "ON" || redLedMode == "AUTO" || buzzerMode == "ON" || buzzerMode == "AUTO") ? true : false;
    return;
  }

  const char *device = doc["device"];
  const char *action = doc["action"];

  Serial.printf("Lenh tu App -> Thiet bi: %s, Hanh dong: %s\n", device, action);

  if (strcmp(device, "led_green") == 0)
  {
    digitalWrite(LED_GREEN_PIN, (strcmp(action, "ON") == 0) ? HIGH : LOW);
  }
  else if (strcmp(device, "led_red") == 0)
  {
    digitalWrite(LED_RED_PIN, (strcmp(action, "ON") == 0) ? HIGH : LOW);
  }
  else if (strcmp(device, "buzzer") == 0)
  {
    if (strcmp(action, "ON") == 0)
      tone(BUZZER_PIN, 1000);
    else
      noTone(BUZZER_PIN);
  }
}

void apply_auto_or_manual_outputs(bool canhBao)
{
  if (greenLedMode == "ON")
  {
    digitalWrite(LED_GREEN_PIN, HIGH);
    greenLedState = true;
  }
  else if (greenLedMode == "OFF")
  {
    digitalWrite(LED_GREEN_PIN, LOW);
    greenLedState = false;
  }
  else
  {
    digitalWrite(LED_GREEN_PIN, canhBao ? LOW : HIGH);
    greenLedState = !canhBao;
  }

  if (redLedMode == "ON")
  {
    digitalWrite(LED_RED_PIN, HIGH);
    redLedState = true;
  }
  else if (redLedMode == "OFF")
  {
    digitalWrite(LED_RED_PIN, LOW);
    redLedState = false;
  }
  else
  {
    digitalWrite(LED_RED_PIN, canhBao ? HIGH : LOW);
    redLedState = canhBao;
  }

  if (buzzerMode == "ON")
  {
    tone(BUZZER_PIN, 1000);
    buzzerState = true;
  }
  else if (buzzerMode == "OFF")
  {
    noTone(BUZZER_PIN);
    digitalWrite(BUZZER_PIN, LOW);
    buzzerState = false;
  }
  else
  {
    if (canhBao)
    {
      tone(BUZZER_PIN, 1000);
      buzzerState = true;
    }
    else
    {
      noTone(BUZZER_PIN);
      digitalWrite(BUZZER_PIN, LOW);
      buzzerState = false;
    }
  }
}

// --- HÀM KẾT NỐI LẠI MQTT BROKER ---
void reconnect()
{
  while (!client.connected())
  {
    if (WiFi.status() != WL_CONNECTED)
    {
      setup_wifi();
      if (WiFi.status() != WL_CONNECTED) return;
    }

    Serial.print("Dang ket noi HiveMQ Cloud...");

    if (client.connect(DEVICE_ID, mqtt_user, mqtt_pass))
    {
      Serial.println(" Thanh cong!");
      client.subscribe(topic_command);
    }
    else
    {
      Serial.print(" That bai, rc=");
      Serial.print(client.state());
      Serial.println(" Thu lai sau 3 giay");
      delay(3000);
    }
  }
}

// --- HÀM XỬ LÝ CHÍNH: ĐỌC SENSOR, UPDATE OLED & GỬI DATA JSON ---
void handle_system_update()
{
  float nhietDo = dht.readTemperature();
  float doAm = dht.readHumidity();
  int gas = analogRead(GAS_ANALOG_PIN);

  if (isnan(nhietDo) || isnan(doAm))
  {
    Serial.println("Loi doc DHT11");
    display.clearDisplay();
    display.setCursor(0, 0);
    display.println("LOI CAM BIEN DHT11");
    display.display();
    return;
  }

  bool canhBao = false;
  if (nhietDo > temp_limit || doAm > hum_limit || gas > gas_limit)
  {
    canhBao = true;
  }

  lastAlertState = canhBao;

  apply_auto_or_manual_outputs(canhBao);

  // Cập nhật OLED
  display.clearDisplay();
  display.setCursor(0, 0);
  display.println("GIAM SAT MOI TRUONG");
  display.setCursor(0, 16);
  display.printf("Nhiet do: %.1f C", nhietDo);
  display.setCursor(0, 30);
  display.printf("Do am:    %.1f %%", doAm);
  display.setCursor(0, 44);
  display.printf("Gas:      %d", gas);
  display.setCursor(0, 56);
  if (canhBao)
    display.println("TRANG THAI: CANH BAO!");
  else
    display.println("TRANG THAI: AN TOAN");
  display.display();

  // Đóng gói dữ liệu JSON gửi lên MQTT (Cú pháp chuẩn ArduinoJson v7)
  JsonDocument doc;
  doc["type"] = "telemetry";
  doc["device_id"] = DEVICE_ID;
  doc["uptime"] = millis() / 1000;

  JsonObject sensors = doc["sensors"].to<JsonObject>();
  sensors["temperature"] = nhietDo;
  sensors["humidity"] = doAm;
  sensors["gas_value"] = gas;
  sensors["gas_alert"] = canhBao;

  JsonObject states = doc["states"].to<JsonObject>();
  states["led_red"] = redLedState ? "ON" : "OFF";
  states["led_green"] = greenLedState ? "ON" : "OFF";
  states["buzzer"] = buzzerState ? "ON" : "OFF";

  JsonObject actuatorModes = doc["actuator_modes"].to<JsonObject>();
  actuatorModes["led_red"] = redLedMode;
  actuatorModes["led_green"] = greenLedMode;
  actuatorModes["buzzer"] = buzzerMode;

  char buffer[512];
  size_t payloadSize = serializeJson(doc, buffer, sizeof(buffer));
  bool publishOk = client.publish(topic_telemetry, buffer, payloadSize);
  if (!publishOk)
  {
    Serial.println("Loi publish telemetry MQTT");
  }

  Serial.print("Nhiet do: "); Serial.print(nhietDo);
  Serial.print(" C | Do am: "); Serial.print(doAm);
  Serial.print(" % | Gas: "); Serial.println(gas);
}

// --- KHỞI TẠO HỆ THỐNG ---
void setup()
{
  Serial.begin(115200);

  pinMode(LED_GREEN_PIN, OUTPUT);
  pinMode(LED_RED_PIN, OUTPUT);
  pinMode(BUZZER_PIN, OUTPUT);
  pinMode(GAS_ANALOG_PIN, INPUT);

  dht.begin();
  Wire.begin(21, 22);

  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C))
  {
    Serial.println("OLED ERROR");
    while (true)
      ;
  }

  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);

  setup_wifi();

  snprintf(topic_telemetry, sizeof(topic_telemetry), "smarthome/%s/telemetry", DEVICE_ID);
  snprintf(topic_command, sizeof(topic_command), "smarthome/%s/command", DEVICE_ID);

  espClient.setInsecure(); // Bỏ qua xác thực CA Certificate để kết nối TLS đơn giản hơn

  client.setServer(mqtt_server, mqtt_port);
  client.setBufferSize(512);
  client.setCallback(callback);
}

void loop()
{
  if (WiFi.status() == WL_CONNECTED)
  {
    if (!client.connected())
    {
      reconnect();
    }
    client.loop();

    unsigned long now = millis();
    if (now - lastMsgTime > interval)
    {
      lastMsgTime = now;
      handle_system_update();
    }
  }
  else
  {
    Serial.println("Mat ket noi WiFi. Dang cho tu dong ket noi lai...");
    delay(1000);
  }
}