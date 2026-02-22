#include <Arduino.h>
#include <HardwareSerial.h>

// --- Pin Definitions ---
// Make sure these match your wiring
#define LORA_RX_PIN 20  // U.RX <--> LORA.TX
#define LORA_TX_PIN 21  // U.TX <--> LORA.RX
#define LORA_M0_PIN 3
#define LORA_M1_PIN 1
#define LORA_AUX_PIN 2
HardwareSerial loraSerial(1);

// --- E220 Configuration Structure ---
struct E220Config {
  byte HEAD;
  byte ADDH;
  byte ADDL;
  byte SPED;
  byte CHAN;
  byte OPTION;
};

// --- Function Prototypes ---
void printConfig(E220Config cfg);
bool readConfig(E220Config &cfg);

void setup() {
  // 1. Initialize Serial Monitor
  Serial.begin(115200);
  delay(2000);
  Serial.println("--- E220 LoRa Module Config Reader ---");

  // 2. Initialize LoRa Pins
  pinMode(LORA_M0_PIN, OUTPUT);
  pinMode(LORA_M1_PIN, OUTPUT);
  pinMode(LORA_AUX_PIN, INPUT);

  // 3. Set to Sleep/Config Mode
  Serial.println("Setting module to configuration mode (M0=HIGH, M1=HIGH)...");
  digitalWrite(LORA_M0_PIN, HIGH);
  digitalWrite(LORA_M1_PIN, HIGH);
  delay(50); // Wait for module to switch mode

  // 4. Initialize LoRa Serial at default 9600 for config mode
  loraSerial.begin(9600, SERIAL_8N1, LORA_RX_PIN, LORA_TX_PIN);
  Serial.println("LoRa serial started at 9600 baud for configuration.");

  // 5. Try to read configuration
  E220Config config;
  if (readConfig(config)) {
    Serial.println("--- Module Configuration Read Successfully! ---");
    printConfig(config);
  } else {
    Serial.println("--- Failed to read module configuration! ---");
    Serial.println("Please check:");
    Serial.println("  - Wiring (especially TX/RX crossover)");
    Serial.println("  - That the correct pins are defined in the sketch");
    Serial.println("  - That the module is powered correctly");
  }

  // 6. Return to Normal Mode
  Serial.println("Setting module back to normal mode (M0=LOW, M1=LOW).");
  digitalWrite(LORA_M0_PIN, LOW);
  digitalWrite(LORA_M1_PIN, LOW);
}

void loop() {
  Serial.println("Configuration check finished. Nothing to do in loop.");
  delay(10000);
}

// Function to read the configuration from the module
bool readConfig(E220Config &cfg) {
  // Clear any old data in the buffer
  while(loraSerial.available()) loraSerial.read();

  // Send the read command (0xC1 three times)
  byte readCommand[] = {0xC1, 0xC1, 0xC1};
  loraSerial.write(readCommand, sizeof(readCommand));

  // Wait for the response from the module (should be 6 bytes)
  unsigned long timeout = millis();
  while (loraSerial.available() < sizeof(E220Config)) {
    if (millis() - timeout > 1000) {
      Serial.println("Timeout waiting for config data.");
      return false;
    }
  }

  // Read the configuration bytes
  loraSerial.readBytes((byte*)&cfg, sizeof(E220Config));

  // Check if the first byte is the expected HEAD (0xC0 or 0xC2)
  return (cfg.HEAD == 0xC0 || cfg.HEAD == 0xC2);
}

// Function to print the configuration in a readable format
void printConfig(E220Config cfg) {
  Serial.print("  - Head: 0x"); Serial.println(cfg.HEAD, HEX);
  Serial.print("  - Address: "); Serial.print(cfg.ADDH, DEC); Serial.print("."); Serial.println(cfg.ADDL, DEC);
  
  Serial.print("  - Air Data Rate: ");
  byte airRate = (cfg.SPED >> 0) & 0b111;
  switch(airRate) {
    case 0b000: Serial.println("0.3 kbps"); break;
    case 0b001: Serial.println("1.2 kbps"); break;
    case 0b010: Serial.println("2.4 kbps"); break;
    case 0b011: Serial.println("4.8 kbps"); break;
    case 0b100: Serial.println("9.6 kbps"); break;
    case 0b101: Serial.println("19.2 kbps"); break;
    default: Serial.println("Unknown"); break;
  }

  Serial.print("  - UART Baud Rate: ");
  byte uartRate = (cfg.SPED >> 3) & 0b111;
  switch(uartRate) {
    case 0b000: Serial.println("1200 bps"); break;
    case 0b001: Serial.println("2400 bps"); break;
    case 0b010: Serial.println("4800 bps"); break;
    case 0b011: Serial.println("9600 bps"); break;
    case 0b100: Serial.println("19200 bps"); break;
    case 0b101: Serial.println("38400 bps"); break;
    case 0b110: Serial.println("57600 bps"); break;
    case 0b111: Serial.println("115200 bps"); break;
    default: Serial.println("Unknown"); break;
  }

  Serial.print("  - Channel: 850.125 + "); Serial.print(cfg.CHAN, DEC); Serial.println(" MHz");

  Serial.print("  - Sub Packet Setting: ");
  byte subPacket = (cfg.OPTION >> 0) & 0b1;
  Serial.println(subPacket == 0 ? "240 bytes" : "200 bytes");

  Serial.print("  - Ambient Noise (RSSI): ");
  byte rssiEnable = (cfg.OPTION >> 1) & 0b1;
  Serial.println(rssiEnable == 0 ? "Disabled" : "Enabled");

  Serial.print("  - Transmit Power: ");
  byte power = (cfg.OPTION >> 2) & 0b11;
   switch(power) {
    case 0b00: Serial.println("30 dBm"); break;
    case 0b01: Serial.println("27 dBm"); break;
    case 0b10: Serial.println("24 dBm"); break;
    case 0b11: Serial.println("21 dBm"); break;
    default: Serial.println("Unknown"); break;
  }
}
