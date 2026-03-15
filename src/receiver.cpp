#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>
#include <HardwareSerial.h>
#include <qrcode.h>
#include <WiFi.h>
#include <WebServer.h>

// --- Pin Definitions from Netlist ---

// LCD Screen (ST7789)
// Using Hardware SPI. GPS module is NOT connected to Receiver.
// Netlist U <--> LCD
#define TFT_SCLK 10 // U.IO10 <--> LCD.SCL
#define TFT_MOSI 7  // U.IO7  <--> LCD.SDA
#define TFT_RST  4  // U.IO4  <--> LCD.RST/LED
#define TFT_DC   5  // U.IO5  <--> LCD.DC/OLED.SDA
#define TFT_CS   6  // U.IO6  <--> LCD.CS/OLED.SCL
#define TFT_BL   0  // U.IO0  <--> LCD.BL
#define TFT_MISO 9  // Dummy MISO (Pin 9/BOOT) to satisfy ESP32-C3 SPI requirements

// LoRa Module (EBYTE E220)
// Netlist U <--> LORA
// IMPORTANT: Pins changed to avoid conflict with USB Serial on ESP32-C3
#define LORA_RX_PIN 20  // U.RX <--> LORA.TX
#define LORA_TX_PIN 21  // U.TX <--> LORA.RX
#define LORA_M0_PIN 3  // U.IO3 <--> LORA.M0
#define LORA_M1_PIN 1  // U.IO1 <--> LORA.M1
#define LORA_AUX_PIN 2 // U.IO2 <--> LORA.AUX (Defined but not used in receiver)
HardwareSerial loraSerial(1);

// --- Dynamic Objects ---
Adafruit_ST7789 *tft = nullptr;

// --- Global State ---
String gpsStatus = "WAITING"; // Status of the REMOTE GPS (on transmitter)
String lat = "0.0";
String lng = "0.0";
String gpsTime = "--:--";
unsigned long lastPacketTime = 0;

// WiFi Credentials
const char* ssid     = "OuziMesh";
const char* password = "trombone311005";
const char* ap_ssid  = "GPS_Tracker_RX";
const char* ap_pass  = "12345678";

// Network Status Globals
String netStatus = "Net: Connecting...";
String netIP = "";

// Web Server
WebServer server(80);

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

// Web Server Handler
void handleRoot() {
  String html = "<!DOCTYPE html><html><head><title>GPS Tracker</title>";
  html += "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">";
  html += "<meta http-equiv=\"refresh\" content=\"5\">"; // Auto-refresh every 5s
  html += "<style>";
  html += "body { font-family: Helvetica, Arial, sans-serif; text-align: center; background-color: #121212; color: #ffffff; margin: 0; padding: 20px; }";
  html += "h1 { color: #03dac6; }";
  html += ".card { background-color: #1e1e1e; padding: 20px; margin: 20px auto; max-width: 400px; border-radius: 12px; box-shadow: 0 4px 6px rgba(0,0,0,0.5); }";
  html += ".label { color: #bbbbbb; font-size: 0.9em; }";
  html += ".value { font-size: 1.4em; font-weight: bold; color: #ffffff; margin-bottom: 15px; display: block; }";
  html += ".btn { display: inline-block; padding: 12px 24px; background-color: #bb86fc; color: #000000; text-decoration: none; border-radius: 25px; font-weight: bold; margin-top: 10px; }";
  html += ".status-live { color: #03dac6; } .status-wait { color: #cf6679; }";
  html += "</style></head><body>";
  
  html += "<h1>GPS Receiver</h1>";
  
  html += "<div class=\"card\">";
  String statusColor = gpsStatus.startsWith("LIVE") ? "status-live" : "status-wait";
  html += "<span class=\"label\">STATUS</span><span class=\"value " + statusColor + "\">" + gpsStatus + "</span>";
  html += "<span class=\"label\">LAST UPDATE</span><span class=\"value\">" + gpsTime + "</span>";
  
  if (lat != "0.0" && lng != "0.0") {
      html += "<span class=\"label\">LATITUDE</span><span class=\"value\">" + lat + "</span>";
      html += "<span class=\"label\">LONGITUDE</span><span class=\"value\">" + lng + "</span>";
      html += "<a class=\"btn\" href=\"https://www.google.com/maps/search/?api=1&query=" + lat + "," + lng + "\" target=\"_blank\">OPEN MAP</a>";
  } else {
      html += "<p>Waiting for GPS data...</p>";
  }
  html += "</div>";
  
  html += "</body></html>";
  
  server.send(200, "text/html", html);
}

void updateScreen(); // Forward declaration

void setup() {
  // 1. Initialize Serial first
  delay(1000); // Wait for power to stabilize
  Serial.begin(115200);
  
  // Wait a moment for Serial, but timeout so we run on battery
  unsigned long serialWait = millis();
  while(!Serial && (millis() - serialWait < 2000));
  
  Serial.println("--- Booting Receiver ---");

  // --- WiFi Init ---
  WiFi.begin(ssid, password);
  Serial.print("Connecting to WiFi");
  int wifiTimeout = 0;
  while (WiFi.status() != WL_CONNECTED && wifiTimeout < 20) { // Wait up to 10s
      delay(500);
      Serial.print(".");
      wifiTimeout++;
  }
  Serial.println();
  if (WiFi.status() == WL_CONNECTED) {
      Serial.println("WiFi Connected: " + WiFi.localIP().toString());
      netStatus = "WiFi: " + String(ssid);
      netIP = WiFi.localIP().toString();
  } else {
      Serial.println("WiFi Connection Failed - Starting Access Point");
      WiFi.disconnect(); // Stop trying to connect
      WiFi.mode(WIFI_AP); // Switch to Access Point mode
      WiFi.softAP(ap_ssid, ap_pass);
      Serial.println("AP Started: " + String(ap_ssid) + " IP: " + WiFi.softAPIP().toString());
      netStatus = "AP: " + String(ap_ssid);
      netIP = WiFi.softAPIP().toString();
  }

  // Start Web Server
  server.on("/", handleRoot);
  server.begin();
  Serial.println("HTTP server started");

  // --- Configure LoRa Mode Pins ---
  // 2. Initialize Screen Object dynamically
  // Use Hardware SPI to avoid bit-banging issues and improve performance
  SPI.begin(TFT_SCLK, TFT_MISO, TFT_MOSI, -1); // SCLK, MISO, MOSI, SS
  tft = new Adafruit_ST7789(&SPI, TFT_CS, TFT_DC, TFT_RST);
  tft->setSPISpeed(4000000); // Lower SPI speed to 4MHz to reduce noise/interference

  // --- Screen Init ---
  // --- Configure Backlight ---
  pinMode(TFT_BL, OUTPUT);
  digitalWrite(TFT_BL, HIGH); // Turn Backlight ON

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
  // Initialize LoRa LAST to ensure SPI init didn't mess up the UART pins/clocks
  // MATCHING lora_pong.cpp CONFIGURATION EXACTLY:
  pinMode(LORA_M0_PIN, OUTPUT);
  pinMode(LORA_M1_PIN, OUTPUT);
  pinMode(LORA_AUX_PIN, INPUT);
  
  // 1. Put LoRa in Sleep Mode (M0=1, M1=1) to ignore ESP32 boot garbage
  digitalWrite(LORA_M0_PIN, HIGH); 
  digitalWrite(LORA_M1_PIN, HIGH);
  delay(100);

  loraSerial.begin(9600, SERIAL_8N1, LORA_RX_PIN, LORA_TX_PIN);
  while (loraSerial.available()) loraSerial.read(); // Clear any startup garbage

  // 2. Wake up LoRa (Normal Mode)
  digitalWrite(LORA_M0_PIN, LOW);
  digitalWrite(LORA_M1_PIN, LOW);
  delay(100);

  Serial.println("LoRa Initialized (Normal Mode)");
  
  // Show Connection Info
  tft->setCursor(10, 10);
  tft->setTextColor(ST77XX_CYAN);
  tft->setTextSize(2);
  tft->println("Waiting for Signal...");
  
  // Show Network Info immediately
  tft->setTextSize(1);
  tft->setTextColor(ST77XX_WHITE);
  tft->setCursor(0, 200); // Bottom of screen
  tft->println(netStatus);
  tft->println(netIP);
  lastPacketTime = millis();
}

void loop() {
  server.handleClient(); // Handle incoming web requests

  if (loraSerial.available()) {
    // Read line-by-line but print raw for debugging
    String incoming = loraSerial.readStringUntil('\n');
    if (incoming.length() > 0) {
      incoming.trim();
      Serial.println("RX: " + incoming); // Print exactly what we got
      lastPacketTime = millis();
      
      // Parse if it looks like our data (contains commas)
      // STRICTER CHECK: Must start with known status to avoid garbage updates
      if (incoming.indexOf(',') > 0 && (incoming.startsWith("WAITING") || incoming.startsWith("LIVE"))) {
          gpsStatus = getValue(incoming, ',', 0);
          lat = getValue(incoming, ',', 1);
          lng = getValue(incoming, ',', 2);
          gpsTime = getValue(incoming, ',', 3);
          updateScreen();
          Serial.println(">> Screen Updated");
          
          // SEND ACK BACK TO TRANSMITTER
          loraSerial.println("ACK");
          Serial.println(">> Sent ACK");
      }
    }
  }

  // Heartbeat to show the loop is running
  static unsigned long lastHeartbeat = 0;
  if (millis() - lastHeartbeat > 1000) {
    lastHeartbeat = millis();
    // Only print if we are NOT receiving, to reduce clutter
    if (loraSerial.available() == 0) {
       Serial.printf("[AUX:%d] Bytes: 0 (Waiting...)\n", digitalRead(LORA_AUX_PIN));
    }
  }
  
  // Monitor AUX pin for activity (Low = Receiving/Transmitting)
  if (digitalRead(LORA_AUX_PIN) == LOW) {
    Serial.println(">> AUX LOW (Activity Detected)");
  }

  // Check for timeout
  static bool timeoutShown = false;
  if (millis() - lastPacketTime > 5000) {
      if (!timeoutShown) {
          tft->setCursor(0, 200);
          tft->setTextSize(2);
          tft->setTextColor(ST77XX_RED, ST77XX_BLACK);
          tft->print("NO SIGNAL!      ");
          timeoutShown = true;
      }
  } else if (timeoutShown) {
      // Clear the warning if signal returns
      tft->setCursor(0, 200);
      tft->setTextColor(ST77XX_BLACK, ST77XX_BLACK);
      tft->print("NO SIGNAL!      ");
      timeoutShown = false;
  }
  
  delay(5); 
}

void drawQrCode(String lat, String lng) {
    // Create the URL for Google Maps
    // Format: http://maps.google.com/maps?q=lat,lng
    String url = "http://maps.google.com/maps?q=" + lat + "," + lng;
    
    // QR Code Constants
    const int QR_VERSION = 3; // Version 3 holds enough data for the URL
    const int QR_SCALE = 3;   // Size of each "pixel" in the QR code
    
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

  // Draw Network Info (Top Right)
  tft->setTextSize(1);
  tft->setTextColor(ST77XX_WHITE, ST77XX_BLACK);
  tft->setCursor(200, 0);
  tft->println(netStatus);
  tft->setCursor(200, 10);
  tft->println(netIP);
  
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