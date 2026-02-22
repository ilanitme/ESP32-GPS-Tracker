#include <Arduino.h>
#include <HardwareSerial.h>

// LoRa Module (EBYTE E220)
#define LORA_RX_PIN 20  // U.RX <--> LORA.TX
#define LORA_TX_PIN 21  // U.TX <--> LORA.RX
#define LORA_M0_PIN 3
#define LORA_M1_PIN 1
#define LORA_AUX_PIN 2
HardwareSerial loraSerial(1);

void setup() {
  Serial.begin(115200);
  delay(2000);
  Serial.println("--- LoRa Pong Test ---");

  pinMode(LORA_M0_PIN, OUTPUT);
  pinMode(LORA_M1_PIN, OUTPUT);
  pinMode(LORA_AUX_PIN, INPUT);
  digitalWrite(LORA_M0_PIN, LOW); // Normal Mode
  digitalWrite(LORA_M1_PIN, LOW); // Normal Mode

  loraSerial.begin(9600, SERIAL_8N1, LORA_RX_PIN, LORA_TX_PIN);
  while (loraSerial.available()) loraSerial.read(); // Clear any startup garbage
  Serial.println("LoRa Initialized and listening...");
}

void loop() {
  if (loraSerial.available()) {
    String msg = loraSerial.readStringUntil('\n');
    msg.trim();
    Serial.print("Received: ");
    Serial.println(msg);

    if (msg == "ping") {
      Serial.println("Sending Pong...");
      // Wait for AUX high before sending
      unsigned long auxTimeout = millis();
      while (digitalRead(LORA_AUX_PIN) == LOW) {
        if (millis() - auxTimeout > 1000) {
          Serial.println("AUX timeout!");
          break;
        }
      }
      delay(50); // Wait for module to stabilize after AUX high
      loraSerial.println("pong");
    }
  }
}
