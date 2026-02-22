#include <Arduino.h>
#include <HardwareSerial.h>
#include <TinyGPS++.h>
#include <Wire.h>
#include "SH1106Wire.h"

// --- Pin Definitions from Netlist ---

// LoRa Module (EBYTE E220)
// Netlist U <--> LORA
// IMPORTANT: Pins changed to avoid conflict with USB Serial on ESP32-C3
#define LORA_RX_PIN 20  // U.RX <--> LORA.TX
#define LORA_TX_PIN 21  // U.TX <--> LORA.RX
#define LORA_M0_PIN 3  // U.IO3 <--> LORA.M0
#define LORA_M1_PIN 1  // U.IO1 <--> LORA.M1
#define LORA_AUX_PIN 2 // U.IO2 <--> LORA.AUX
HardwareSerial loraSerial(0); // Use UART0 (Shared with Debug/USB)

// GPS Module (BN-180)
// Netlist U <--> GPS
#define GPS_RX_PIN 10 // U.IO10 <--> GPS.TX
#define GPS_TX_PIN 7  // U.IO7  <--> GPS.RX
HardwareSerial gpsSerial(1); // Use UART1 (Dedicated for GPS)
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
  
  // 1. Put LoRa in Sleep Mode (M0=1, M1=1) to ignore ESP32 boot garbage
  digitalWrite(LORA_M0_PIN, HIGH);
  digitalWrite(LORA_M1_PIN, HIGH);
  delay(100);

  loraSerial.begin(9600, SERIAL_8N1, LORA_RX_PIN, LORA_TX_PIN);

  // 2. Wake up LoRa (Normal Mode)
  digitalWrite(LORA_M0_PIN, LOW);
  digitalWrite(LORA_M1_PIN, LOW);
  delay(100);
  
  Serial.println("LoRa Initialized (Normal Mode)");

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
  delay(1000); // Allow LoRa module to stabilize

  // Initialize GPS on UART1
  gpsSerial.begin(9600, SERIAL_8N1, GPS_RX_PIN, GPS_TX_PIN);
}

String lastAck = "None";

void loop() {
  // 1. Listen for ACK from Receiver
  if (loraSerial.available()) {
    String incoming = loraSerial.readStringUntil('\n');
    incoming.trim();
    if (incoming.length() > 0) {
        Serial.println("RX: " + incoming);
        if (incoming.startsWith("ACK")) {
            lastAck = "Received!";
            digitalWrite(LED_PIN, HIGH); delay(50); digitalWrite(LED_PIN, LOW);
        }
    }
  }

  // 2. Read data from GPS
  while (gpsSerial.available() > 0) {
    char c = gpsSerial.read();
    gps.encode(c);
  }

  // 3. Send data via LoRa every 2 seconds
  static unsigned long lastSend = 0;
  if (millis() - lastSend > 2000) {
    lastSend = millis();

    String msg = "";
    
    // Check if we have a valid location fix
    if (gps.location.isValid()) {
      msg += "LIVE,";
      msg += String(gps.location.lat(), 6) + ",";
      msg += String(gps.location.lng(), 6) + ",";
      
      String hour = (gps.time.hour() < 10) ? "0" + String(gps.time.hour()) : String(gps.time.hour());
      String minute = (gps.time.minute() < 10) ? "0" + String(gps.time.minute()) : String(gps.time.minute());
      msg += hour + ":" + minute;
      
    } else {
      // No fix yet
      msg = "WAITING,0.0,0.0,";
      msg += "Sats:" + String(gps.satellites.value());
    }
    
    // Debug: If GPS is not connected, fallback to simulation for testing
    if (gps.charsProcessed() < 10) msg = "LIVE,32.085300,34.781800,SIMULATED";
    
    // Blink LED
    digitalWrite(LED_PIN, HIGH); delay(50); digitalWrite(LED_PIN, LOW);

    // Update OLED
    display.clear();
    display.setTextAlignment(TEXT_ALIGN_LEFT);
    display.drawString(0, 0, "TX Status:");
    
    if (gps.location.isValid()) {
        display.drawString(0, 15, "GPS: Fix (" + String(gps.satellites.value()) + ")");
    } else {
        display.drawString(0, 15, "GPS: Search (" + String(gps.satellites.value()) + ")");
    }
    
    display.drawString(0, 30, "ACK: " + lastAck);
    display.display();

    // Wait for LoRa module to be ready (AUX high)
    unsigned long auxTimeout = millis();
    while (digitalRead(LORA_AUX_PIN) == LOW) {
      if (millis() - auxTimeout > 500) { // 500ms timeout
        Serial.println("LoRa AUX pin timeout!");
        break;
      }
    }
    delay(50); // Wait for module to stabilize after AUX high

    // Send to LoRa
    while (loraSerial.available()) loraSerial.read(); // Clear buffer before sending
    loraSerial.println(msg);
    Serial.print("Sent: ");
    Serial.println(msg);
  }
}