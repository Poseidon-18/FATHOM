/*
  FATHOM - ESP32 sensor logger + Firebase Realtime Database
  Hardware retained from the supplied Hardware1.ino:
  - DYP-L081MTW sonar: Serial1, RX GPIO 32, TX GPIO 33
  - GNSS modem: Serial2, RX GPIO 16, TX GPIO 17
  - MPU6050: I2C SDA 21, SCL 22
  - DS18B20: OneWire GPIO 4
  - LittleFS local CSV logging
  - Firebase upload every 5 seconds over a phone hotspot (2.4 GHz Wi-Fi)

  IMPORTANT:
  This version uses unauthenticated Realtime Database REST writes.
  It will only work if your RTDB rules permit unauthenticated writes.
  Public rules are unsafe for a deployed project; see the setup notes
  provided with this code and switch to authenticated rules before deployment.
*/

#include <LittleFS.h>
#include <Wire.h>
#include <OneWire.h>
#include <DallasTemperature.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <math.h>

// ---------------- USER SETTINGS ----------------

// Enter the name and password of your PHONE HOTSPOT.
// ESP32 generally requires a 2.4 GHz hotspot.
#define WIFI_SSID       "One Plus Nord CE5 z8b6"
#define WIFI_PASSWORD   "Namitha532001"

// Your FATHOM Realtime Database URL.
// Do not add /sensor_data.json here.
const char* FIREBASE_DATABASE_URL =
  https://fathom-b6262-default-rtdb.asia-southeast1.firebasedatabase.app;

// Upload interval
const unsigned long UPLOAD_INTERVAL_MS = 5000;

// ---------------- HARDWARE ----------------

OneWire wire(4);
DallasTemperature temp(&wire);

WiFiClientSecure firebaseClient;

// ---------------- TIMING ----------------

unsigned long lastUploadMs = 0;
unsigned long lastWiFiAttemptMs = 0;
const unsigned long WIFI_RETRY_INTERVAL_MS = 10000;

// ---------------- HELPERS ----------------

String ask(const char* cmd) {
  while (Serial2.available()) Serial2.read();

  Serial2.println(cmd);
  String response;
  unsigned long start = millis();

  while (millis() - start < 1500) {
    while (Serial2.available()) {
      response += (char)Serial2.read();
    }

    if (response.indexOf("OK") >= 0 ||
        response.indexOf("ERROR") >= 0) {
      break;
    }
    delay(1);
  }

  return response;
}

float ping() {
  while (Serial1.available()) Serial1.read();

  Serial1.write(0x55);
  unsigned long start = millis();

  while (millis() - start < 300) {
    if (Serial1.available() < 4) {
      delay(1);
      continue;
    }

    if (Serial1.read() != 0xFF) continue;

    int highByte = Serial1.read();
    int lowByte  = Serial1.read();
    int checksum = Serial1.read();

    if (((0xFF + highByte + lowByte) & 0xFF) == checksum) {
      return (highByte * 256 + lowByte) / 10.0;
    }
  }

  return -1;
}

float tilt() {
  Wire.beginTransmission(0x68);
  Wire.write(0x3B);

  if (Wire.endTransmission(false) != 0) return -1;
  if (Wire.requestFrom(0x68, 6) != 6) return -1;

  int16_t values[3];

  for (int i = 0; i < 3; i++) {
    int highByte = Wire.read();
    values[i] = (highByte << 8) | Wire.read();
  }

  float x = values[0];
  float y = values[1];
  float z = values[2];

  return atan2(sqrt(x * x + y * y), z) * 180.0 / PI;
}

String csvField(const String& value) {
  String result = "\"";
  for (size_t i = 0; i < value.length(); i++) {
    if (value[i] == '"') result += "\"\"";
    else result += value[i];
  }
  result += "\"";
  return result;
}

// Returns the comma-separated field at the requested zero-based index.
String getField(const String& input, int wantedIndex) {
  int start = 0;

  for (int index = 0; index < wantedIndex; index++) {
    int comma = input.indexOf(',', start);
    if (comma < 0) return "";
    start = comma + 1;
  }

  int end = input.indexOf(',', start);
  if (end < 0) end = input.length();

  return input.substring(start, end);
}

String jsonNumber(float value, int decimals = 2) {
  if (!isfinite(value)) return "null";
  return String(value, decimals);
}

void connectWiFi() {
  if (WiFi.status() == WL_CONNECTED) return;

  Serial.println("Connecting to phone hotspot...");
  WiFi.mode(WIFI_STA);
  WiFi.begin(One Plus Nord CE5 z8b6,Namitha532001);

  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED &&
         millis() - start < 15000) {
    Serial.print(".");
    delay(300);
  }

  if (WiFi.status() == WL_CONNECTED) {
    Serial.println();
    Serial.print("Wi-Fi connected. ESP32 IP: ");
    Serial.println(WiFi.localIP());
  } else {
    Serial.println();
    Serial.println("Wi-Fi not connected. Local logging will continue.");
  }
}

// Push one reading to /sensor_data.
// POST creates a new unique child, preserving historical readings.
bool uploadToFirebase(
  float boatTilt,
  float waterTemp,
  float depthCm,
  float spreadCm,
  int goodPings,
  const String& confidence,
  const String& gpsRaw
) {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("Firebase upload skipped: Wi-Fi disconnected.");
    return false;
  }

  String utc       = getField(gpsRaw, 0);
  String latitude  = getField(gpsRaw, 1);
  String longitude = getField(gpsRaw, 2);
  String hdopText  = getField(gpsRaw, 3);
  String altitude  = getField(gpsRaw, 4);
  String fix       = getField(gpsRaw, 5);
  String cog       = getField(gpsRaw, 6);
  String kmh       = getField(gpsRaw, 7);
  String knots     = getField(gpsRaw, 8);
  String date      = getField(gpsRaw, 9);
  String satellites = getField(gpsRaw, 10);

  // Build JSON. Missing sensor/GPS values are sent as null.
  String json = "{";
  json += "\"boat_tilt_deg\":" + jsonNumber(boatTilt) + ",";
  json += "\"water_temp_c\":" +
          ((waterTemp == DEVICE_DISCONNECTED_C) ? String("null") : jsonNumber(waterTemp)) + ",";
  json += "\"depth_cm\":" +
          ((depthCm < 0) ? String("null") : jsonNumber(depthCm, 1)) + ",";
  json += "\"ping_spread_cm\":" +
          ((spreadCm < 0) ? String("null") : jsonNumber(spreadCm, 2)) + ",";
  json += "\"good_pings\":" + String(goodPings) + ",";
  json += "\"confidence\":\"" + confidence + "\",";
  json += "\"gps_utc\":\"" + utc + "\",";
  json += "\"latitude\":" + (latitude.length() ? jsonNumber(latitude.toFloat(), 6) : String("null")) + ",";
  json += "\"longitude\":" + (longitude.length() ? jsonNumber(longitude.toFloat(), 6) : String("null")) + ",";
  json += "\"hdop\":" + (hdopText.length() ? jsonNumber(hdopText.toFloat(), 2) : String("null")) + ",";
  json += "\"altitude_m\":" + (altitude.length() ? jsonNumber(altitude.toFloat(), 2) : String("null")) + ",";
  json += "\"gps_fix\":\"" + fix + "\",";
  json += "\"course_deg\":" + (cog.length() ? jsonNumber(cog.toFloat(), 2) : String("null")) + ",";
  json += "\"speed_kmh\":" + (kmh.length() ? jsonNumber(kmh.toFloat(), 2) : String("null")) + ",";
  json += "\"speed_knots\":" + (knots.length() ? jsonNumber(knots.toFloat(), 2) : String("null")) + ",";
  json += "\"gps_date\":\"" + date + "\",";
  json += "\"satellites\":" + (satellites.length() ? String(satellites.toInt()) : String("null")) + ",";
  json += "\"device_uptime_ms\":" + String(millis());
  json += "}";

  String url = String("https://fathom-b6262-default-rtdb.asia-southeast1.firebasedatabase.app") + "/sensor_data.json";

  HTTPClient http;
  http.setTimeout(7000);

  if (!http.begin(firebaseClient, url)) {
    Serial.println("Firebase HTTP begin failed.");
    return false;
  }

  http.addHeader("Content-Type", "application/json");
  int httpCode = http.POST(json);
  String response = http.getString();
  http.end();

  if (httpCode >= 200 && httpCode < 300) {
    Serial.println("Firebase upload successful.");
    Serial.print("Firebase response: ");
    Serial.println(response);
    return true;
  }

  Serial.print("Firebase upload failed. HTTP code: ");
  Serial.println(httpCode);
  Serial.println(response);
  Serial.println("Check Realtime Database rules and Wi-Fi connection.");
  return false;
}

// ---------------- SETUP ----------------

void setup() {
  Serial.begin(115200);

  Serial1.begin(115200, SERIAL_8N1, 32, 33);  // Sonar
  Serial2.begin(115200, SERIAL_8N1, 16, 17);  // GNSS modem

  Wire.begin(21, 22);  // MPU6050 SDA, SCL

  Wire.beginTransmission(0x68);
  Wire.write(0x6B);
  Wire.write(0);
  Wire.endTransmission();

  temp.begin();

  if (!LittleFS.begin(true)) {
    Serial.println("LittleFS memory failed.");
  } else {
    Serial.println("LittleFS ready.");
  }

  // Configure HTTPS client.
  // setInsecure() skips certificate verification; use certificate
  // validation for a production/deployed device.
  firebaseClient.setInsecure();

  connectWiFi();

  delay(5000);
  ask("AT+QGPS=1");

  Serial.println();
  Serial.println("FATHOM logger started.");
  Serial.println("Type p to print saved CSV data.");
  Serial.println("Type d to delete saved CSV data.");
  Serial.println("Firebase path: /sensor_data");
}

// ---------------- MAIN LOOP ----------------

void loop() {
  // Keep Wi-Fi available, but don't stop sensor logging if it is down.
  if (WiFi.status() != WL_CONNECTED &&
      millis() - lastWiFiAttemptMs >= WIFI_RETRY_INTERVAL_MS) {
    lastWiFiAttemptMs = millis();
    connectWiFi();
  }

  // Serial commands for local log.
  if (Serial.available()) {
    char command = Serial.read();

    if (command == 'p') {
      File file = LittleFS.open("/log.csv", "r");
      while (file && file.available()) {
        Serial.write(file.read());
      }
      if (file) file.close();
    }

    if (command == 'd') {
      LittleFS.remove("/log.csv");
      Serial.println("Saved local data deleted.");
    }
  }

  // Take 10 sonar readings and sort valid readings.
  float readings[10];
  int goodPings = 0;

  for (int k = 0; k < 10; k++) {
    float value = ping();

    if (value > 0) {
      int j = goodPings++;
      while (j > 0 && readings[j - 1] > value) {
        readings[j] = readings[j - 1];
        j--;
      }
      readings[j] = value;
    }

    delay(100);
  }

  float medianDepth = -1;
  float pingSpread = -1;

  if (goodPings > 0) {
    medianDepth =
      (readings[(goodPings - 1) / 2] + readings[goodPings / 2]) / 2.0;

    float mean = 0;
    float squaredDifferences = 0;

    for (int k = 0; k < goodPings; k++) {
      mean += readings[k] / goodPings;
    }

    for (int k = 0; k < goodPings; k++) {
      squaredDifferences +=
        (readings[k] - mean) * (readings[k] - mean);
    }

    if (goodPings > 1) {
      pingSpread = sqrt(squaredDifferences / (goodPings - 1));
    }
  }

  // Read GNSS location.
  String response = ask("AT+QGPSLOC=2");
  String gps = "";

  int gpsStart = response.indexOf("+QGPSLOC: ");
  if (gpsStart >= 0) {
    int dataStart = gpsStart + 10;
    int dataEnd = response.indexOf('\r', dataStart);
    if (dataEnd < 0) dataEnd = response.length();
    gps = response.substring(dataStart, dataEnd);
    gps.trim();
  }

  float hdop = 99;
  if (gps.length() > 0) {
    String hdopText = getField(gps, 3);
    if (hdopText.length() > 0) hdop = hdopText.toFloat();
  }

  // Read MPU6050 and DS18B20.
  float boatTilt = tilt();

  temp.requestTemperatures();
  float waterTemp = temp.getTempCByIndex(0);

  // Calculate confidence using the original project thresholds.
  String confidence = "MEDIUM";

  if (goodPings < 5 || gps == "" || boatTilt < 0 || boatTilt > 15) {
    confidence = "LOW";
  } else if (goodPings >= 8 && pingSpread <= 2 &&
             boatTilt <= 5 && hdop <= 2) {
    confidence = "HIGH";
  }

  // Parse GPS fields for the local CSV log.
  String utc        = getField(gps, 0);
  String latitude   = getField(gps, 1);
  String longitude  = getField(gps, 2);
  String hdopField  = getField(gps, 3);
  String altitude   = getField(gps, 4);
  String fix        = getField(gps, 5);
  String cog        = getField(gps, 6);
  String kmh        = getField(gps, 7);
  String knots      = getField(gps, 8);
  String date       = getField(gps, 9);
  String satellites = getField(gps, 10);

  // Save locally. Header and row now have matching columns.
  bool isNewFile = !LittleFS.exists("/log.csv");
  File file = LittleFS.open("/log.csv", "a");

  if (file) {
    if (isNewFile) {
      file.println("tilt,temp,depth_cm,spread_cm,good_pings,confidence,utc,lat,lon,hdop,alt,fix,cog,kmh,knots,date,satellites");
    }

    String row =
      String(boatTilt, 2) + "," +
      String(waterTemp, 2) + "," +
      String(medianDepth, 1) + "," +
      String(pingSpread, 2) + "," +
      String(goodPings) + "," +
      confidence + "," +
      csvField(utc) + "," +
      csvField(latitude) + "," +
      csvField(longitude) + "," +
      csvField(hdopField) + "," +
      csvField(altitude) + "," +
      csvField(fix) + "," +
      csvField(cog) + "," +
      csvField(kmh) + "," +
      csvField(knots) + "," +
      csvField(date) + "," +
      csvField(satellites);

    file.println(row);
    file.close();
  } else {
    Serial.println("Could not open local CSV log.");
  }

  // Serial Monitor output.
  Serial.println("---------------------------");

  if (medianDepth < 0) Serial.println("Depth       : not measured");
  else Serial.println("Depth       : " + String(medianDepth, 1) + " cm");

  if (goodPings > 1) {
    Serial.println("Ping spread : " + String(pingSpread, 1) + " cm");
  }

  Serial.println("Good pings  : " + String(goodPings) + " out of 10");
  Serial.println("Confidence  : " + confidence);

  if (boatTilt < 0) Serial.println("Boat tilt   : sensor not found");
  else Serial.println("Boat tilt   : " + String(boatTilt, 1) + " degrees");

  if (waterTemp == DEVICE_DISCONNECTED_C) {
    Serial.println("Water temp  : sensor not found");
  } else {
    Serial.println("Water temp  : " + String(waterTemp, 1) + " C");
  }

  if (gps == "") {
    Serial.println("Location    : no GPS fix");
  } else {
    Serial.println("Latitude    : " + latitude);
    Serial.println("Longitude   : " + longitude);
    Serial.println("GPS HDOP    : " + String(hdop, 1));
  }

  // Upload at 5-second intervals. Local logging continues even if
  // Firebase is unavailable. Each POST creates a historical record.
  if (millis() - lastUploadMs >= UPLOAD_INTERVAL_MS) {
    lastUploadMs = millis();

    if (WiFi.status() == WL_CONNECTED) {
      uploadToFirebase(
        boatTilt,
        waterTemp,
        medianDepth,
        pingSpread,
        goodPings,
        confidence,
        gps
      );
    } else {
      Serial.println("Firebase upload skipped: waiting for Wi-Fi.");
    }
  }

  delay(100);
}
