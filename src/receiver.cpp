#include <WiFi.h>
#include <WebServer.h>
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>
#include <HardwareSerial.h>
#include <qrcode.h>

// --- Pin Definitions from Netlist ---

// LCD Screen (ST7789)
// Using Software SPI. Note that pin functions are shared on the PCB.
// Netlist U <--> LCD
#define TFT_SCLK 10 // U.IO10 <--> LCD.SCL/GPS.TX
#define TFT_MOSI 7  // U.IO7  <--> LCD.SDA/GPS.RX
#define TFT_RST  4  // U.IO4  <--> LCD.RST/LED
#define TFT_DC   5  // U.IO5  <--> LCD.DC/OLED.SDA
#define TFT_CS   6  // U.IO6  <--> LCD.CS/OLED.SCL
#define TFT_BL   0  // U.IO0  <--> LCD.BL

// LoRa Module (EBYTE E220)
// Netlist U <--> LORA
// IMPORTANT: Pins changed to avoid conflict with USB Serial on ESP32-C3
#define LORA_RX_PIN 21  // U.RX <--> LORA.TX
#define LORA_TX_PIN 20  // U.TX <--> LORA.RX
#define LORA_M0_PIN 3  // U.IO3 <--> LORA.M0
#define LORA_M1_PIN 1  // U.IO1 <--> LORA.M1
#define LORA_AUX_PIN 2 // U.IO2 <--> LORA.AUX (Defined but not used in receiver)
HardwareSerial loraSerial(1);

// --- Dynamic Objects ---
Adafruit_ST7789 *tft = nullptr;
IPAddress localIP;

// --- Web Server ---
WebServer server(80);
const char* ssid = "LoRa_Tracker";
const char* password = "";

// --- Global State ---
String gpsStatus = "WAITING";
String lat = "0.0";
String lng = "0.0";
String gpsTime = "--:--";

// Helper to parse CSV data
String getValue(String data, char separator, int index) {
    int found = 0;
    int strIndex[] = { 0, -1 };
    int maxIndex = data.length() - 1;
    for (int i = 0; i <= maxIndex && found <= index; i++) {
        if (data.charAt(i) == separator || i == maxIndex) {
            found++;
            strIndex[0] = strIndex[1] + 1;
            strIndex[1] = (i == maxIndex) ? i + 1 : i;
        }
    }
    return found > index ? data.substring(strIndex[0], strIndex[1]) : "";
}

// HTML Page
void handleRoot() {
    String html = "<!DOCTYPE html><html><head><meta name='viewport' content='width=device-width, initial-scale=1.0'>";
    html += "<meta http-equiv='refresh' content='2'>";
    html += "</head><body style='background:#000; color:#fff; text-align:center; font-family:sans-serif;'>";
    html += "<h1>Receiver</h1><h3>" + gpsStatus + "</h3>";
    html += "<p>Lat: " + lat + "<br>Lng: " + lng + "</p>";
    html += "<p>Time: " + gpsTime + "</p>";
    if (lat != "0.0") {
        html += "<a href='https://www.google.com/maps/search/?api=1&query=" + lat + "," + lng + "' target='_blank' style='color:#0ff; font-size:24px; text-decoration:none; border:2px solid #0ff; padding:10px; border-radius:10px; display:inline-block;'>OPEN MAP</a>";
    }
    html += "</body></html>";
    server.send(200, "text/html", html);
}

void updateScreen(); // Forward declaration

void setup() {
  // 1. Initialize Serial first
  Serial.begin(115200);
  while(!Serial); // Wait for Serial monitor to connect
  Serial.println("--- Booting Receiver ---");

  // --- Configure LoRa Mode Pins ---
  pinMode(LORA_M0_PIN, OUTPUT);
  pinMode(LORA_M1_PIN, OUTPUT);
  pinMode(LORA_AUX_PIN, INPUT); // AUX pin is input
  digitalWrite(LORA_M0_PIN, LOW); // Normal Mode
  digitalWrite(LORA_M1_PIN, LOW); // Normal Mode

  // --- Configure Backlight ---
  pinMode(TFT_BL, OUTPUT);
  digitalWrite(TFT_BL, HIGH); // Turn Backlight ON

  // 2. Initialize Screen Object dynamically
  tft = new Adafruit_ST7789(TFT_CS, TFT_DC, TFT_MOSI, TFT_SCLK, TFT_RST);

  // --- Screen Init ---
  // Manual Reset
  pinMode(TFT_RST, OUTPUT);
  digitalWrite(TFT_RST, HIGH); delay(50);
  digitalWrite(TFT_RST, LOW);  delay(50);
  digitalWrite(TFT_RST, HIGH); delay(50);

  // Init ST7789
  tft->init(240, 320); 
  tft->setRotation(1); 
  tft->invertDisplay(true); // Required for many ST7789 modules to fix colors/black screen
  tft->fillScreen(ST77XX_BLACK); 
  
  // Splash Screen
  tft->setTextColor(ST77XX_CYAN);
  tft->setTextSize(3);
  tft->setCursor(50, 100);
  tft->println("TRACKER");
  tft->setTextSize(2);
  tft->setTextColor(ST77XX_WHITE);
  tft->setCursor(70, 140);
  tft->println("Receiver");
  delay(1500);
  tft->fillScreen(ST77XX_BLACK);
  
  // --- LoRa ---
  loraSerial.begin(9600, SERIAL_8N1, LORA_RX_PIN, LORA_TX_PIN);

  // --- WiFi ---
  WiFi.softAP(ssid, password);
  localIP = WiFi.softAPIP();
  
  // Show Connection Info
  tft->setCursor(10, 10);
  tft->setTextColor(ST77XX_CYAN);
  tft->setTextSize(2);
  tft->println("Waiting for Signal...");
  
  tft->setCursor(10, 200);
  tft->setTextSize(1);
  tft->setTextColor(ST77XX_WHITE);
  tft->print("WiFi: "); tft->print(ssid);
  tft->print("  IP: "); tft->println(localIP);
  
  server.on("/", handleRoot);
  server.begin();
}

void loop() {
  server.handleClient();

  if (loraSerial.available()) {
    String incoming = loraSerial.readStringUntil('\n');
    incoming.trim();
    if (incoming.length() > 0) {
      Serial.println("LoRa: " + incoming);
      if (incoming.indexOf(',') > 0) {
        gpsStatus = getValue(incoming, ',', 0);
        lat = getValue(incoming, ',', 1);
        lng = getValue(incoming, ',', 2);
        gpsTime = getValue(incoming, ',', 3);
        updateScreen();
      }
    }
  }

  // Heartbeat to show the loop is running
  static unsigned long lastHeartbeat = 0;
  if (millis() - lastHeartbeat > 1000) {
    lastHeartbeat = millis();
    Serial.print(".");
  }
}

void drawQrCode(String lat, String lng) {
    // Create the URL for Google Maps
    // Format: http://maps.google.com/maps?q=lat,lng
    String url = "http://maps.google.com/maps?q=" + lat + "," + lng;
    
    // QR Code Constants
    const int QR_VERSION = 3; // Version 3 holds enough data for the URL
    const int QR_SCALE = 5;   // Size of each "pixel" in the QR code
    
    // Create the QR code
    QRCode qrcode;
    uint8_t qrcodeData[qrcode_getBufferSize(QR_VERSION)];
    qrcode_initText(&qrcode, qrcodeData, QR_VERSION, 0, url.c_str());
    
    // Calculate centering
    int qrSize = qrcode.size * QR_SCALE;
    int startX = (240 - qrSize) / 2; // Center X (Screen width 240)
    int startY = 140;                // Start Y (Below text info)

    // Draw Quiet Zone (White Background) - Critical for fast scanning
    // Adds a white border around the QR code so the camera can see it against the black screen
    int padding = 2 * QR_SCALE;
    tft->fillRect(startX - padding, startY - padding, qrSize + (2 * padding), qrSize + (2 * padding), ST77XX_WHITE);

    // Draw the QR Code
    for (uint8_t y = 0; y < qrcode.size; y++) {
        for (uint8_t x = 0; x < qrcode.size; x++) {
            // Only draw black modules (data). The background is already white.
            if (qrcode_getModule(&qrcode, x, y)) {
                tft->fillRect(startX + (x * QR_SCALE), startY + (y * QR_SCALE), QR_SCALE, QR_SCALE, ST77XX_BLACK);
            }
        }
    }
}

void updateScreen() {
  // FLICKER FIX: Don't clear the whole screen. 
  // Only clear if we switch modes (Waiting <-> Live), otherwise just overwrite text.
  static bool wasLive = false;
  static bool firstRun = true;
  bool isLive = (lat != "0.0");
  static String lastLat = "";
  static String lastLng = "";

  if (firstRun || isLive != wasLive) {
      tft->fillScreen(ST77XX_BLACK);
      // Redraw WiFi info since we cleared screen
      tft->setCursor(10, 200);
      tft->setTextSize(1);
      tft->setTextColor(ST77XX_WHITE);
      tft->print("WiFi: "); tft->print(ssid);
      tft->print("  IP: "); tft->println(localIP);
      firstRun = false;
  }
  wasLive = isLive;

  tft->setCursor(0, 0);
  tft->setTextSize(2);
  tft->setTextColor(ST77XX_WHITE, ST77XX_BLACK); // Draw with Black background to overwrite old text
  tft->print("Status: ");
  
  if (gpsStatus.startsWith("LIVE")) tft->setTextColor(ST77XX_GREEN, ST77XX_BLACK);
  else tft->setTextColor(ST77XX_RED, ST77XX_BLACK);
  tft->println(gpsStatus + "    "); // Spaces to clear leftovers
  
  if (isLive) {
    tft->setTextColor(ST77XX_GREEN, ST77XX_BLACK);
    tft->setTextSize(3);
    tft->setCursor(0, 40);
    tft->println(lat + "  ");
    tft->println(lng + "  ");
    
    tft->setTextSize(2);
    tft->setTextColor(ST77XX_YELLOW, ST77XX_BLACK);
    tft->println("Time: " + gpsTime + "   ");

    // Only redraw QR if coordinates changed (to save CPU/Flicker)
    if (lat != lastLat || lng != lastLng) {
        drawQrCode(lat, lng);
        lastLat = lat;
        lastLng = lng;
    }
  } else {
    tft->setTextColor(ST77XX_RED, ST77XX_BLACK);
    tft->setTextSize(2);
    tft->setCursor(0, 60);
    tft->println("Waiting for GPS... ");
    
    tft->setCursor(0, 90);
    tft->println(gpsTime + "       ");
  }
}