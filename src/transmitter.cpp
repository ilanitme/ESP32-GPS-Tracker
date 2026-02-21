#include <Arduino.h>
#include <HardwareSerial.h>
#include <TinyGPS++.h>
#include <Wire.h>
#include "SH1106Wire.h"

// --- Pin Definitions from Netlist ---

// LoRa Module (EBYTE E220)
// Netlist U <--> LORA
// IMPORTANT: Pins changed to avoid conflict with USB Serial on ESP32-C3
#define LORA_RX_PIN 21  // U.RX <--> LORA.TX
#define LORA_TX_PIN 20  // U.TX <--> LORA.RX
#define LORA_M0_PIN 3  // U.IO3 <--> LORA.M0
#define LORA_M1_PIN 1  // U.IO1 <--> LORA.M1
#define LORA_AUX_PIN 2 // U.IO2 <--> LORA.AUX
HardwareSerial loraSerial(1);

// GPS Module (BN-180)
// Netlist U <--> GPS
#define GPS_RX_PIN 10 // U.IO10 <--> GPS.TX
#define GPS_TX_PIN 7  // U.IO7  <--> GPS.RX
HardwareSerial gpsSerial(0);
TinyGPSPlus gps;

// OLED Display (SH1106)
// Netlist U <--> OLED
// SDA: IO5, SCL: IO6
SH1106Wire display(0x3C, 5, 6);

// Status LED
// Netlist U <--> (Shared with LCD_RST)
#define LED_PIN 4 // U.IO4 <--> LCD-RST/LED

void setup() {
  // Debug Serial (USB)
  Serial.begin(115200);
  delay(2000);
  Serial.println("--- GPS Tracker Transmitter Starting ---");

  // Initialize LED
  pinMode(LED_PIN, OUTPUT);

  // Initialize LoRa Mode & AUX Pins
  pinMode(LORA_M0_PIN, OUTPUT);
  pinMode(LORA_M1_PIN, OUTPUT);
  pinMode(LORA_AUX_PIN, INPUT);
  digitalWrite(LORA_M0_PIN, LOW); // Normal Mode
  digitalWrite(LORA_M1_PIN, LOW); // Normal Mode
  
  // Initialize LoRa
  loraSerial.begin(9600, SERIAL_8N1, LORA_RX_PIN, LORA_TX_PIN);
  Serial.println("LoRa Initialized");

  // Initialize GPS
  gpsSerial.begin(9600, SERIAL_8N1, GPS_RX_PIN, GPS_TX_PIN);
  Serial.println("GPS Serial Initialized");

  // Initialize OLED
  display.init();
  display.flipScreenVertically();
  display.setFont(ArialMT_Plain_10);
  
  // --- FIX FOR BLACK SCREEN ON SH1106 ---
  // Some SH1106 clones need the SSD1306 "Charge Pump" command to turn on.
  // We send this manually via I2C.
  Wire.beginTransmission(0x3C);
  Wire.write(0x00); // Command Stream
  Wire.write(0x8D); // Charge Pump Setting
  Wire.write(0x14); // Enable Charge Pump
  Wire.endTransmission();
  display.setContrast(255); 
  // --------------------------------------

  // Show startup message
  display.clear();
  display.drawString(0, 0, "Starting...");
  display.display();
}

void loop() {
  // 1. Read data from GPS
  while (gpsSerial.available() > 0) {
    char c = gpsSerial.read();
    gps.encode(c);
  }

  // 2. Send data via LoRa every 1 second
  static unsigned long lastSend = 0;
  if (millis() - lastSend > 1000) {
    lastSend = millis();

    String msg = "";
    static double lastLat = 0.0;
    static double lastLng = 0.0;
    
    // Check if we have a valid location fix
    if (gps.location.isValid()) {
      digitalWrite(LED_PIN, !digitalRead(LED_PIN)); // Blink LED
      
      lastLat = gps.location.lat();
      lastLng = gps.location.lng();

      msg += "LIVE,";
      msg += String(lastLat, 6) + ",";
      msg += String(lastLng, 6) + ",";
      
      String hour = (gps.time.hour() < 10) ? "0" + String(gps.time.hour()) : String(gps.time.hour());
      String minute = (gps.time.minute() < 10) ? "0" + String(gps.time.minute()) : String(gps.time.minute());
      msg += hour + ":" + minute;
      
    } else if (lastLat != 0.0) {
      // Signal lost, but we have a previous location
      digitalWrite(LED_PIN, LOW); 
      msg += "LAST,"; // Mark as 'LAST' known instead of LIVE or WAITING
      msg += String(lastLat, 6) + ",";
      msg += String(lastLng, 6) + ",";
      msg += "Lost Signal";
    } else {
      // No fix yet since power on
      digitalWrite(LED_PIN, LOW); // LED Off
      msg = "WAITING,0.0,0.0,Sats:" + String(gps.satellites.value());
    }

    // Update OLED
    display.clear();
    display.setTextAlignment(TEXT_ALIGN_LEFT);
    display.drawString(0, 0, "TX Status:");
    
    if (gps.location.isValid()) {
        display.drawString(0, 15, "GPS: Fix");
        display.drawString(0, 30, "Lat: " + String(gps.location.lat(), 4));
        display.drawString(0, 45, "Lng: " + String(gps.location.lng(), 4));
    } else {
        display.drawString(0, 15, "GPS: Search");
        display.drawString(0, 30, "Sats: " + String(gps.satellites.value()));
    }
    display.display();

    // Wait for LoRa module to be ready (AUX high)
    unsigned long auxTimeout = millis();
    while (digitalRead(LORA_AUX_PIN) == LOW) {
      if (millis() - auxTimeout > 500) { // 500ms timeout
        Serial.println("LoRa AUX pin timeout!");
        break;
      }
    }

    // Send to LoRa
    loraSerial.println(msg);
    Serial.print("Sent: ");
    Serial.println(msg);
    
    if (millis() > 5000 && gps.charsProcessed() < 10) {
      Serial.println("WARNING: No GPS data received: Check wiring (TX<->RX)!");
    }
  }
}