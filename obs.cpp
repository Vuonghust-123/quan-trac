#include <WiFi.h>
#include <AsyncTCP.h>
#include <ESPAsyncWebServer.h>
#include <Arduino_JSON.h>
#include <Wire.h>
#include <Adafruit_Sensor.h>
#include <Adafruit_BME280.h>
#include <LiquidCrystal_I2C.h>
#include <FirebaseESP32.h>
#include <HTTPClient.h>
#include <time.h>                 

//----------------------------------------Defines LCD custom characters
#define temp_CustomChar   0
#define humd_CustomChar   1
#define pres_CustomChar   2
#define degree_CustomChar 3

//----------------------------------------Cấu hình Cảm biến Khói (MQ Sensor)
#define SMOKE_PIN 35

//----------------------------------------Thông tin kết nối mạng WiFi
const char* ssid = "AI";
const char* password = "12345678";

//----------------------------------------Thông số Firebase Cloud
#define FIREBASE_HOST "do-khong-khi-bao-khoi-ga-default-rtdb.firebaseio.com"
#define FIREBASE_AUTH "AIzaSyDHPJ-GvGz1uLX4iOVOZFJy7jcZwQRCKw"

// Khởi tạo các đối tượng Firebase
FirebaseData firebaseData;
FirebaseConfig config;
FirebaseAuth auth;

float temp_Val, humd_Val, pres_Val;
int smoke_Val;
float smoke_Volt;
String smoke_Status = "An toan";

// ====================================================================
// CAU HINH NTP - DONG BO GIO THUC DE GHI LICH SU VAO DUNG GIO TRON
// ====================================================================
const char* ntpServer = "pool.ntp.org";
const long  gmtOffset_sec = 7 * 3600;   // GMT+7 Vietnam
const int   daylightOffset_sec = 0;
int lastLoggedSlot = -1;                
bool timeSynced = false;                

// ====================================================================
// BIẾN TOÀN CỤC KIỂM SOÁT GỬI TIN PUSHOVER & ĐỒNG BỘ LỊCH SỬ
// ====================================================================
bool isAlerted = false;

// Quản lý thời gian chạy ngầm, loại bỏ hoàn toàn delay gây đơ mạch
unsigned long previousMillis = 0;
const long interval = 2000;
unsigned long uptime_Counter = 0;

// Mảng ký tự đặc biệt cho LCD
byte temp_CustomChar_Array[] = { B00100, B01010, B01010, B01110, B11111, B11111, B11111, B01110 };
byte humd_CustomChar_Array[] = { B00100, B00100, B01010, B01010, B10001, B10001, B10001, B01110 };
byte pres_CustomChar_Array[] = { B00100, B10001, B00100, B00100, B00100, B01110, B01110, B00100 };
byte degree_CustomChar_Array[] = { B00110, B01001, B01001, B00110, B00000, B00000, B00000, B00000 };

Adafruit_BME280 bme;
LiquidCrystal_I2C lcd(0x27, 20, 4);
JSONVar JSON_All_Data_Received;

AsyncWebServer server(80);
AsyncEventSource events("/events");

// Khai báo trước trang HTML (sẽ định nghĩa ở cuối file)
extern const char MAIN_page[] PROGMEM;

// ====================================================================
// HÀM ĐẨY THÔNG BÁO PUSHOVER LÊN ĐIỆN THOẠI
// ====================================================================
String urlencode(String str);

void sendPushoverNotification(String message) {
  if (WiFi.status() != WL_CONNECTED) return;

  HTTPClient http;
  http.begin("https://api.pushover.net/1/messages.json");
  http.addHeader("Content-Type", "application/x-www-form-urlencoded");

  String postData = "token=anshj1t5ozzfdzn3hvjy8h2vhctcom"
                    "&user=ud18tkak6cckg9qkfzzww7g5wuwmk3"
                    "&title=" + urlencode("⚠️ HUST AIR ALERT") +
                    "&message=" + urlencode(message) +
                    "&priority=1";

  int httpCode = http.POST(postData);
  if (httpCode > 0) {
    Serial.printf(">> Pushover Sent OK, Response Code: %d\n", httpCode);
  } else {
    Serial.printf(">> Pushover Failed, Error: %s\n", http.errorToString(httpCode).c_str());
  }
  http.end();
}

String urlencode(String str) {
    String encodedString = "";
    char c;
    char charBuf[50];
    for (int i = 0; i < str.length(); i++) {
        c = str.charAt(i);
        if (isalnum(c)) {
            encodedString += c;
        } else {
            sprintf(charBuf, "%%%02X", c);
            encodedString += charBuf;
        }
    }
    return encodedString;
}

// ====================================================================
// HAM LAY CHUOI GIO HIEN TAI DANG "HH:MM" VA "YYYY-MM-DD HH:MM:SS"
// ====================================================================
bool getFormattedTime(struct tm &timeinfo, String &hhmm, String &fullTime) {
  if (!getLocalTime(&timeinfo, 2000)) {  
    return false;
  }
  char bufHHMM[6];
  char bufFull[20];
  strftime(bufHHMM, sizeof(bufHHMM), "%H:%M", &timeinfo);
  strftime(bufFull, sizeof(bufFull), "%Y-%m-%d %H:%M:%S", &timeinfo);
  hhmm = String(bufHHMM);
  fullTime = String(bufFull);
  return true;
}

// ====================================================================
// HÀM GHI LOG CẢNH BÁO LÊN CLOUD FIREBASE KHI XẢY RA SỰ KIỆN CHÁY
// ====================================================================
void logAlertToFirebase(String type, int val) {
  struct tm timeinfo;
  String hhmm, fullTime;
  bool gotTime = getFormattedTime(timeinfo, hhmm, fullTime);

  FirebaseJson alertJson;
  alertJson.set("event", type);
  alertJson.set("adc_value", val);
  alertJson.set("timestamp", uptime_Counter);
  alertJson.set("time", gotTime ? fullTime : "x");   

  if (Firebase.pushJSON(firebaseData, "/sensors/alerts", alertJson)) {
    Serial.println(">> Logged Alert Event to Cloud [OK]");
  }
}

// ====================================================================
// HAM DAY DU LIEU LICH SU LEN FIREBASE
// ====================================================================
void logHistoryToFirebase(String hhmm, String fullTime) {
  if (WiFi.status() != WL_CONNECTED) return;

  FirebaseJson historyJson;

  if (isnan(temp_Val)) historyJson.set("temperature", "x");
  else historyJson.set("temperature", temp_Val);

  if (isnan(humd_Val)) historyJson.set("humidity", "x");
  else historyJson.set("humidity", humd_Val);

  if (isnan(pres_Val)) historyJson.set("pressure", "x");
  else historyJson.set("pressure", pres_Val);

  if (smoke_Val < 0) historyJson.set("gas", "x");
  else historyJson.set("gas", smoke_Val);

  historyJson.set("timestamp", uptime_Counter);
  historyJson.set("time_label", hhmm);      
  historyJson.set("time_full", fullTime);   

  if (Firebase.pushJSON(firebaseData, "/sensors/history", historyJson)) {
    Serial.println(">>>> [CRITICAL] Climate History Logged to Cloud at " + hhmm);
  }
}

//________________________________________________________________________________get_Sensor_Data()
void get_Sensor_Data() {
  temp_Val = bme.readTemperature();
  humd_Val = bme.readHumidity();
  pres_Val = bme.readPressure() / 100.0F;
  smoke_Val = analogRead(SMOKE_PIN);
  smoke_Volt = ((float)smoke_Val * 3.3) / 4095.0;

  if (smoke_Val < 110) {
    smoke_Status = "An toan";
  }
  else if (smoke_Val >= 110 && smoke_Val < 150) {
    smoke_Status = "Chu y";
  }
  else if (smoke_Val >= 150 && smoke_Val < 180) {
    smoke_Status = "Canh bao";
  }
  else if (smoke_Val >= 180 && smoke_Val < 220) {
    smoke_Status = "Nguy hiem";
    if (!isAlerted) {
      sendPushoverNotification("Phát hiện khói ở mức NGUY HIỂM! Chỉ số ADC: " + String(smoke_Val));
      logAlertToFirebase("NGUY HIEM", smoke_Val);
      isAlerted = true;
    }
  }
  else {
    smoke_Status = "RAT NGUY HIEM";
    if (!isAlerted) {
      sendPushoverNotification("BÁO ĐỘNG ĐỎ: Nồng nộ khói RẤT NGUY HIỂM! Chỉ số ADC: " + String(smoke_Val));
      logAlertToFirebase("RAT NGUY HIEM", smoke_Val);
      isAlerted = true;
    }
  }

  if (smoke_Val < 150 && isAlerted) {
    sendPushoverNotification("Hệ thống an toàn trở lại. Chỉ số ADC hiện tại: " + String(smoke_Val));
    logAlertToFirebase("AN TOAN", smoke_Val);
    isAlerted = false;
  }

  // Monitor Serial Log
  Serial.println();
  Serial.println("--------------Sensor Data");
  Serial.print("Temperature = ");   Serial.print(temp_Val);  Serial.println(" °C");
  Serial.print("Humidity    = ");   Serial.print(humd_Val);  Serial.println(" %");
  Serial.print("Pressure    = ");   Serial.print(pres_Val);  Serial.println(" hPa");
  Serial.print("Smoke ADC   = ");   Serial.println(smoke_Val);
  Serial.print("Status      = ");   Serial.println(smoke_Status);
  Serial.println("--------------");

  // Hiển thị ra màn hình LCD 20x4
  lcd.setCursor(0,0); lcd.write(temp_CustomChar);
  lcd.setCursor(2,0); lcd.print("Temp: "); lcd.setCursor(8,0); lcd.print(temp_Val); lcd.setCursor(19,0); lcd.print("C");
  lcd.setCursor(0,1); lcd.write(humd_CustomChar);
  lcd.setCursor(2,1); lcd.print("Humd: "); lcd.setCursor(8,1); lcd.print(humd_Val); lcd.setCursor(19,1); lcd.print("%");
  lcd.setCursor(0,2); lcd.write(pres_CustomChar);
  lcd.setCursor(2,2); lcd.print("Pres: "); lcd.setCursor(8,2); lcd.print(pres_Val); lcd.setCursor(17,2); lcd.print("hPa");
  
  // [SỬA TẠI ĐÂY]: In đè khoảng trống để xóa sạch ký tự cũ trước khi ghi đè số mới[cite: 1]
  lcd.setCursor(0,3); lcd.print("Gas:     "); // In sẵn khoảng trắng tại vùng hiển thị số[cite: 1]
  lcd.setCursor(4,3); lcd.print(smoke_Val);    // Ghi số thực tế đè lên[cite: 1]
  
  lcd.setCursor(9,3); lcd.print("           "); lcd.setCursor(9,3);
  if (smoke_Val < 110) lcd.print("SAFE");
  else if (smoke_Val >= 110 && smoke_Val < 150) lcd.print("ATTENTION");
  else if (smoke_Val >= 150 && smoke_Val < 180) lcd.print("WARNING");
  else if (smoke_Val >= 180 && smoke_Val < 220) lcd.print("DANGER");
  else lcd.print("EXTREME!");
}

//________________________________________________________________________________Send_Data_to_Both_Servers()
void Send_Data_to_Both_Servers() {
  get_Sensor_Data();

  // 1. ĐÓNG GÓI CHO LOCAL WEB SERVER [SỬA]: Thêm trường smoke_Val gửi lên Web[cite: 1]
  JSON_All_Data_Received["temp_Val"]     = temp_Val;
  JSON_All_Data_Received["humd_Val"]     = humd_Val;
  JSON_All_Data_Received["pres_Val"]     = pres_Val;
  JSON_All_Data_Received["smoke_Val"]    = smoke_Val;      // Thêm dòng này để cập nhật số ADC chuẩn lên web[cite: 1]
  JSON_All_Data_Received["smoke_Status"] = smoke_Status;

  String jsonString_Send_All_Data_received = JSON.stringify(JSON_All_Data_Received);
  events.send(jsonString_Send_All_Data_received.c_str(), "allDataJSON", millis());

  // 2. ĐỒNG BỘ ĐẦY ĐỦ THÔNG TIN LÊN CLOUD FIREBASE
  uptime_Counter += interval / 1000;
  String macAddr = WiFi.macAddress();

  FirebaseJson cloudJson;
  cloudJson.set("temperature", temp_Val);
  cloudJson.set("humidity", humd_Val);
  cloudJson.set("pressure", pres_Val);
  cloudJson.set("gas", smoke_Val);
  cloudJson.set("smoke_status", smoke_Status);
  cloudJson.set("MAC_Addr", macAddr);
  cloudJson.set("timeSent", uptime_Counter);

  if (Firebase.setJSON(firebaseData, "/sensors/current", cloudJson)) {
    Serial.println(">> Firebase Realtime Sync [OK]");
  }
}

// ====================================================================
// KIEM TRA MOC GIO TRON 30 PHUT (xx:00 VA xx:30) DE GHI LICH SU
// ====================================================================
void checkAndLogHistoryByClock() {
  struct tm timeinfo;
  String hhmm, fullTime;

  if (!getFormattedTime(timeinfo, hhmm, fullTime)) {
    timeSynced = false;
    return;
  }
  timeSynced = true;

  int minute = timeinfo.tm_min;
  int second = timeinfo.tm_sec;

  if ((minute == 0 || minute == 30) && second < 5) {
    int slot = timeinfo.tm_yday * 48 + timeinfo.tm_hour * 2 + (minute == 30 ? 1 : 0);
    if (slot != lastLoggedSlot) {
      lastLoggedSlot = slot;
      logHistoryToFirebase(hhmm, fullTime);
    }
  }
}

void setup() {
  Serial.begin(115200);
  delay(1000);
  pinMode(SMOKE_PIN, INPUT);

  lcd.init();
  lcd.backlight();
  lcd.createChar(temp_CustomChar, temp_CustomChar_Array);
  lcd.createChar(humd_CustomChar, humd_CustomChar_Array);
  lcd.createChar(pres_CustomChar, pres_CustomChar_Array);
  lcd.createChar(degree_CustomChar, degree_CustomChar_Array);
  lcd.clear();

  unsigned status = bme.begin(0x76);
  if (!status) {
    Serial.println("Could not find a valid BME280 sensor!");
    lcd.setCursor(0,0); lcd.print("BME280 Error!");
    while (1) delay(10);
  }

  WiFi.mode(WIFI_STA);
  lcd.setCursor(1,0); lcd.print("Connecting to WiFi");
  WiFi.begin(ssid, password);

  int connecting_process_timed_out = 40;
  while (WiFi.status() != WL_CONNECTED) {
    Serial.print("."); delay(500);
    if (connecting_process_timed_out > 0) connecting_process_timed_out--;
    if (connecting_process_timed_out == 0) {
      lcd.clear(); lcd.setCursor(0,0); lcd.print("WiFi Conn Failed");
      delay(1000); ESP.restart();
    }
  }

  lcd.clear(); lcd.setCursor(0,0); lcd.print("WiFi Connected!"); delay(1500); lcd.clear();

  configTime(gmtOffset_sec, daylightOffset_sec, ntpServer);
  struct tm timeinfo;
  lcd.setCursor(0,0); lcd.print("Syncing time...");
  int ntp_retry = 10;
  while (!getLocalTime(&timeinfo) && ntp_retry > 0) {
    delay(500);
    ntp_retry--;
  }
  if (ntp_retry > 0) {
    timeSynced = true;
    Serial.println(&timeinfo, ">> NTP Time Synced: %Y-%m-%d %H:%M:%S");
  } else {
    Serial.println(">> NTP Sync FAILED, history log may use 'x' until reconnected.");
  }
  lcd.clear();

  config.host = FIREBASE_HOST;
  config.signer.tokens.legacy_token = FIREBASE_AUTH;
  Firebase.begin(&config, &auth);
  Firebase.reconnectWiFi(true);

  server.on("/", HTTP_GET, [](AsyncWebServerRequest *request){
    request->send_P(200, "text/html", MAIN_page);
  });

  events.onConnect([](AsyncEventSourceClient *client){
    client->send("hello!", NULL, millis(), 10000);
  });

  server.addHandler(&events);
  server.begin();

  lcd.clear(); lcd.setCursor(0,0); lcd.print("IP address :"); lcd.setCursor(0,1); lcd.print(WiFi.localIP());
  delay(2000); lcd.clear();
}

void loop() {
  unsigned long currentMillis = millis();

  if (currentMillis - previousMillis >= interval) {
    previousMillis = currentMillis;
    Send_Data_to_Both_Servers();
  }

  checkAndLogHistoryByClock();
}

// ====================================================================
// KHỐI GIAO DIỆN LOCAL WEB PAGE 
// ====================================================================
const char MAIN_page[] PROGMEM = R"=====(
<!DOCTYPE HTML><html>
<head>
  <title>ESP32 Weather Station</title>
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <meta charset="utf-8">
  <style>
    html {font-family: Arial; display: inline-block; text-align: center;}
    p {font-size: 1.2rem;}
    body {margin: 0;}
    .topnav {overflow: hidden; background-color: #4B6584; color: white; font-size: 1.7rem;}
    .content {padding: 20px;}
    .card {background-color: white; box-shadow: 2px 2px 12px 1px rgba(140,140,140,.5); padding: 10px; border-radius: 8px;}
    .cards {max-width: 800px; margin: 0 auto; display: grid; grid-gap: 20px; grid-template-columns: repeat(auto-fit, minmax(200px, 1fr));}
    .reading {font-size: 1.4rem; font-weight: bold;}
  </style>
</head>
<body>
  <div class="topnav">
    <h3>HUST LOCAL MONITOR SYSTEM</h3>
  </div>
  <div class="content">
    <div class="cards">
      <div class="card">
        <h4>TEMPERATURE</h4><p><span class="reading" id="temp">--</span> &deg;C</p>
      </div>
      <div class="card">
        <h4>HUMIDITY</h4><p><span class="reading" id="humd">--</span> %</p>
      </div>
      <div class="card">
        <h4>PRESSURE</h4><p><span class="reading" id="pres">--</span> hPa</p>
      </div>
      <!-- [SỬA ĐỒ TRÊN WEB]: Tách riêng dòng hiển thị giá trị số ADC khói[cite: 1] -->
      <div class="card">
        <h4>GAS STATUS</h4>
        <p>ADC: <span class="reading" id="smoke_val">--</span></p>
        <p>Status: <span class="reading" id="smoke">--</span></p>
      </div>
    </div>
  </div>
<script>
if (!!window.EventSource) {
 var source = new EventSource('/events');
 source.addEventListener('open', function(e) { console.log("Events Connected"); }, false);
 source.addEventListener('error', function(e) { if (e.readyState == EventSource.CLOSED) { console.log("Events Disconnected"); } }, false);

 source.addEventListener('allDataJSON', function(e) {
    var obj = JSON.parse(e.data);
    document.getElementById("temp").innerHTML = obj.temp_Val;
    document.getElementById("humd").innerHTML = obj.humd_Val;
    document.getElementById("pres").innerHTML = obj.pres_Val;
    document.getElementById("smoke_val").innerHTML = obj.smoke_Val; // Nhận số ADC thực tế từ ESP32[cite: 1]
    document.getElementById("smoke").innerHTML = obj.smoke_Status;
 }, false);
}
</script>
</body>
</html>
)=====";
