#include <ESP8266WiFi.h>            // ESP8266 WiFi kütüphanesi
#include <WiFiClientSecure.h>       // HTTPS için güvenli istemci
#include <ESP8266HTTPClient.h>      // HTTP/HTTPS istekleri
#include <ArduinoJson.h>            // JSON oluşturma ve parse
#include <Wire.h>                   // I2C haberleşme
#include <Adafruit_INA219.h>        // INA219 akım/voltaj sensörü
#include <OneWire.h>                // DS18B20 için OneWire protokolü
#include <DallasTemperature.h>      // DS18B20 sıcaklık sensörü

// ====== WiFi ======
const char* ssid = "FiberHGW_TPBE02";     // Wi-Fi SSID
const char* password = "nLYbybzsMr3E";    // Wi-Fi şifresi
const char* ssid2 = "GalaxyS20FE";     // Wi-Fi SSID 2
const char* password2 = "Erenhotspot54";    // Wi-Fi şifresi 2

// ====== Render Sunucu Adresi ======
const char* serverUrl = "https://smartsocket.onrender.com/api/data"; // Veri POST edilecek API

// ====== TCA9548A ======
#define TCAADDR 0x70                 // TCA9548A I2C adresi
void tcaselect(uint8_t i) {          // Hangi kanalı aktif edeceğimizi seçen fonksiyon
  if (i > 7) return;                 // 0-7 arası olmalı
  Wire.beginTransmission(TCAADDR);   // TCA haberleşme başlat
  Wire.write(1 << i);                // İlgili kanalı aktif etme
  Wire.endTransmission();            // Gönder
}

// ====== Sensörler ======
Adafruit_INA219 ina219[4];           // 4 adet INA219 sensörü

#define ONE_WIRE_BUS_0 D0            // DS18B20 sensör pinleri
#define ONE_WIRE_BUS_1 D5
#define ONE_WIRE_BUS_2 D6
#define ONE_WIRE_BUS_3 D7

OneWire oneWire0(ONE_WIRE_BUS_0);    // OneWire objeleri
OneWire oneWire1(ONE_WIRE_BUS_1);
OneWire oneWire2(ONE_WIRE_BUS_2);
OneWire oneWire3(ONE_WIRE_BUS_3);

DallasTemperature sensors0(&oneWire0); // DS18B20 objeleri
DallasTemperature sensors1(&oneWire1);
DallasTemperature sensors2(&oneWire2);
DallasTemperature sensors3(&oneWire3);

// ====== Limitler ======
const float TEMP_LIMIT = 80.0;       // Max sıcaklık limiti
const float CURRENT_LIMIT = 1.8;     // Max akım limiti (A)
const float VOLTAGE_MIN = 11.0;      // Min voltaj
const float VOLTAGE_MAX = 13.0;      // Max voltaj

// ====== Zamanlayıcı ======
unsigned long lastSend = 0;          // Son gönderme zamanı
const unsigned long sendInterval = 3000; // 3 saniyede bir gönderme

bool connectWiFi() {
  Serial.print("Wi-Fi bağlanıyor (1) ");
  WiFi.begin(ssid, password);
  unsigned long startTime = millis();

  while (WiFi.status() != WL_CONNECTED && millis() - startTime < 5000) {
    Serial.print(".");
    delay(300);
  }

  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("\nWi-Fi Bağlandı!");
    Serial.println(WiFi.localIP());
    return true;
  }

  Serial.println("\n1. Wi-Fi başarısız, 2. Wi-Fi deneniyor...");
  WiFi.disconnect();

  WiFi.begin(ssid2, password2);
  startTime = millis();

  while (WiFi.status() != WL_CONNECTED && millis() - startTime < 5000) {
    Serial.print(".");
    delay(300);
  }

  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("\nWi-Fi Bağlandı!");
    Serial.println(WiFi.localIP());
    return true;
  }

  Serial.println("\nHiçbir Wi-Fi ağına bağlanılamadı!");
  return false;
}

void setup() {
  Serial.begin(115200);              // Seri haberleşme
  Wire.begin(D2, D1);                // I2C pinleri: SDA=D2, SCL=D1
  WiFi.mode(WIFI_STA);

  connectWiFi();

  // INA219 başlat
  for (int i = 0; i < 4; i++) {
    tcaselect(i);                    // Her sensör için MUX kanal seçimi
    if (!ina219[i].begin()) {       // Başlatmayı deneme
      Serial.printf("INA219 %d başlatılamadı!\n", i);
    }
  }

  // DS18B20 başlat
  sensors0.begin();
  sensors1.begin();
  sensors2.begin();
  sensors3.begin();

  Serial.println("Sistem başlatıldı!");
}

void loop() {
  if (WiFi.status() != WL_CONNECTED) {   // WiFi bağlantı sorgulaması
    Serial.println("WiFi bağlantısı koptu, yeniden bağlanılıyor...");
    connectWiFi();
    return;
  }

  unsigned long now = millis();
  if (now - lastSend >= sendInterval) {  // 3 saniye süresini sorgulama
    lastSend = now;

    float temp[4], volt[4], curr[4], power[4]; // Sensör değerleri
    bool alert[4][4];                          // Uyarı durumları

    // DS18B20 ölçümleri
    sensors0.requestTemperatures();        // Tüm sensörleri tetikleme
    sensors1.requestTemperatures();
    sensors2.requestTemperatures();
    sensors3.requestTemperatures();

    temp[0] = sensors0.getTempCByIndex(0);  // Sıcaklık okuma
    temp[1] = sensors1.getTempCByIndex(0);
    temp[2] = sensors2.getTempCByIndex(0);
    temp[3] = sensors3.getTempCByIndex(0);

    // INA219 ölçümleri
    for (int i = 0; i < 4; i++) {
      tcaselect(i);                         // İlgili INA kanalını seçme
      curr[i] = ina219[i].getCurrent_mA() / 1000.0; // mA → A dönüştürme
      volt[i] = ina219[i].getBusVoltage_V();        // Voltaj okuma
      power[i] = curr[i] * volt[i];                // Güç hesaplama (W)

      alert[i][0] = (temp[i] > TEMP_LIMIT || temp[i] == DEVICE_DISCONNECTED_C);     // Sıcaklık alarmı
      alert[i][1] = (curr[i] > CURRENT_LIMIT);                                       // Akım alarmı
      alert[i][2] = (volt[i] < VOLTAGE_MIN || volt[i] > VOLTAGE_MAX);                // Voltaj alarmı
      alert[i][3] = alert[i][0] || alert[i][1] || alert[i][2];                       // Genel alarm
    }

    // JSON verisi oluştur
    DynamicJsonDocument doc(2048);
    for (int i = 0; i < 4; i++) {
      String key = "monitor" + String(i + 1);     // monitor1, monitor2, monitor3, monitor4
      JsonObject m = doc.createNestedObject(key);
      JsonObject hat = m.createNestedObject("hat1");

      JsonObject tempObj = hat.createNestedObject("temperature");
      tempObj["value"] = temp[i];                 // Sıcaklık değeri
      tempObj["alert"] = alert[i][0];             // Alarm durumu

      JsonObject currObj = hat.createNestedObject("current");
      currObj["value"] = curr[i];
      currObj["alert"] = alert[i][1];

      JsonObject voltObj = hat.createNestedObject("voltage");
      voltObj["value"] = volt[i];
      voltObj["alert"] = alert[i][2];

      JsonObject powObj = hat.createNestedObject("power");
      powObj["value"] = power[i];
      powObj["alert"] = alert[i][3];
    }

    String jsonString;
    serializeJson(doc, jsonString);         // JSON'u stringe çevirme
    Serial.println("Gönderilen veri:");
    Serial.println(jsonString);

    // HTTPS POST
    WiFiClientSecure client;
    client.setInsecure();                   // Sertifika doğrulama kapalı ise

    HTTPClient https;
    if (https.begin(client, serverUrl)) {   // Sunucuya bağlanma
      https.addHeader("Content-Type", "application/json");
      int httpCode = https.POST(jsonString);  // POST gönderme
      Serial.printf("HTTP Kod: %d\n", httpCode);

      if (httpCode > 0) {
        String payload = https.getString();   // Sunucu cevabı
        Serial.println(payload);
      } else {
        Serial.printf("Hata: %s\n", https.errorToString(httpCode).c_str());
      }
      https.end();
    } else {
      Serial.println("HTTPS bağlantısı başlatılamadı!");
    }
  }
}
