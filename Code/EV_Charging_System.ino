#include <SPI.h>
#include <MFRC522.h>
#include <Wire.h>
#include <Adafruit_INA219.h>

// ==========================================
// PIN CONFIGURATION
// ==========================================

// RFID RC522
#define SS_PIN    5
#define RST_PIN   21

// INA219 I2C
#define I2C_SDA   15
#define I2C_SCL   22

// Buzzer and LEDs
#define BUZZER_PIN     25
#define GREEN_LED_PIN  27
#define RED_LED_PIN    14

// ULN2003 Stepper Motor IN1, IN2, IN3, IN4
const int stepperPins[4] = {16, 17, 32, 33};

// Four-state full-step sequence
const int stepSequence[4][4] = {
  {1, 1, 0, 0},
  {0, 1, 1, 0},
  {0, 0, 1, 1},
  {1, 0, 0, 1}
};

// ==========================================
// OBJECTS
// ==========================================

MFRC522 rfid(SS_PIN, RST_PIN);
Adafruit_INA219 ina219;

// ==========================================
// RFID AUTHORIZATION
// ==========================================

byte authorizedUID[4] = {
  0x09, 0x0E, 0xCD, 0x06
};

bool allowAnyCardForDemo = false;

// ==========================================
// SYSTEM VARIABLES
// ==========================================

bool isCharging = false;
bool inaConnected = false;

unsigned long lastTelemetryTime = 0;

const unsigned long telemetryInterval = 1500;

// Stepper phase tracking
int currentPhase = 0;

// ==========================================
// SETUP
// ==========================================

void setup() {

  Serial.begin(115200);
  delay(300);

  // 1. Initialize RFID
  SPI.begin();
  rfid.PCD_Init();

  Serial.println("\n[OK] RFID-RC522 Initialized");
  Serial.println("[INFO] SS=5, RST=22");

  rfid.PCD_DumpVersionToSerial();

  // 2. Initialize LEDs and buzzer
  pinMode(GREEN_LED_PIN, OUTPUT);
  pinMode(RED_LED_PIN, OUTPUT);
  pinMode(BUZZER_PIN, OUTPUT);

  setIdleStateLEDs();

  // 3. Initialize stepper motor
  for (int i = 0; i < 4; i++) {
    pinMode(stepperPins[i], OUTPUT);
    digitalWrite(stepperPins[i], LOW);
  }

  // 4. Initialize INA219
  Wire.begin(I2C_SDA, I2C_SCL);

  if (ina219.begin()) {

    inaConnected = true;

    Serial.println("[OK] INA219 Power Sensor Ready.");

  } else {

    inaConnected = false;

    Serial.println("[INFO] INA219 Not Detected.");
    Serial.println("[INFO] RFID and Motor will work normally.");
  }

  // 5. Startup sound
  beepStartup();

  Serial.println("\n================================");
  Serial.println(" RFID EV CHARGING STATION");
  Serial.println("================================");
  Serial.println("[READY] Tap your RFID card now...\n");
}

// ==========================================
// MAIN LOOP
// ==========================================

void loop() {

  // Check RFID card
  if (rfid.PICC_IsNewCardPresent() &&
      rfid.PICC_ReadCardSerial()) {

    handleRFIDScan();

    rfid.PICC_HaltA();
    rfid.PCD_StopCrypto1();
  }

  // INA219 telemetry every 1.5 seconds
  if (isCharging &&
      inaConnected &&
      millis() - lastTelemetryTime >= telemetryInterval) {

    lastTelemetryTime = millis();

    printPowerTelemetry();
  }
}

// ==========================================
// RFID SCAN HANDLING
// ==========================================

void handleRFIDScan() {

  Serial.print("Card UID: ");

  bool match = (rfid.uid.size == 4);

  for (byte i = 0; i < rfid.uid.size; i++) {

    if (rfid.uid.uidByte[i] < 0x10) {
      Serial.print("0");
    }

    Serial.print(rfid.uid.uidByte[i], HEX);
    Serial.print(" ");

    if (i < 4 &&
        rfid.uid.uidByte[i] != authorizedUID[i]) {

      match = false;
    }
  }

  Serial.println();

  // Authorization check
  if (allowAnyCardForDemo || match) {

    Serial.println("[ACCESS GRANTED]");

    if (!isCharging) {

      startChargingSession();

    } else {

      stopChargingSession();
    }

  } else {

    Serial.println("[DENIED] Unauthorized Card!");

    beepError();
    blinkRedError();
  }
}

// ==========================================
// START CHARGING SESSION
// ==========================================

void startChargingSession() {

  Serial.println("\n>>> ACCESS GRANTED");
  Serial.println(">>> Engaging Charger...");

  beepSuccess();

  digitalWrite(RED_LED_PIN, LOW);
  digitalWrite(GREEN_LED_PIN, HIGH);

  // Move stepper 90 degrees forward
  moveStepper(512);

  isCharging = true;

  lastTelemetryTime = millis();

  Serial.println(">>> CHARGING ACTIVE!");
  Serial.println(">>> Power Monitoring Started.\n");
}

// ==========================================
// STOP CHARGING SESSION
// ==========================================

void stopChargingSession() {

  Serial.println("\n>>> SESSION ENDED");
  Serial.println(">>> Retracting Charger...");

  beepSuccess();

  // Stop charging state
  isCharging = false;

  // Move stepper 90 degrees backward
  moveStepper(-512);

  setIdleStateLEDs();

  Serial.println(">>> Charging Stopped.");
  Serial.println(">>> Station Idle.\n");
}

// ==========================================
// STEPPER MOTOR CONTROL
// ==========================================

void moveStepper(int steps) {

  int dir = (steps > 0) ? 1 : -1;

  int totalSteps = abs(steps);

  Serial.print("[MOTOR] Moving ");
  Serial.print(totalSteps);
  Serial.println(" steps.");

  for (int s = 0; s < totalSteps; s++) {

    // Maintain previous motor phase
    currentPhase = (currentPhase + dir + 4) % 4;

    for (int p = 0; p < 4; p++) {

      digitalWrite(
        stepperPins[p],
        stepSequence[currentPhase][p]
      );
    }

    delay(3);
  }

  // Turn off motor coils
  for (int i = 0; i < 4; i++) {

    digitalWrite(stepperPins[i], LOW);
  }

  Serial.println("[MOTOR] Movement Complete.");
}

// ==========================================
// INA219 POWER TELEMETRY
// ==========================================

void printPowerTelemetry() {

  float busVoltage = ina219.getBusVoltage_V();

  float current_mA = ina219.getCurrent_mA();

  float power_mW = ina219.getPower_mW();

  if (abs(current_mA) < 1.0) {
    current_mA = 0.0;
  }

  if (abs(power_mW) < 1.0) {
    power_mW = 0.0;
  }

  Serial.println("---------- POWER DATA ----------");

  Serial.print("Voltage : ");
  Serial.print(busVoltage, 2);
  Serial.println(" V");

  Serial.print("Current : ");
  Serial.print(current_mA, 1);
  Serial.println(" mA");

  Serial.print("Power   : ");
  Serial.print(power_mW, 1);
  Serial.println(" mW");

  Serial.println("--------------------------------");
}

// ==========================================
// LED CONTROL
// ==========================================

void setIdleStateLEDs() {

  digitalWrite(GREEN_LED_PIN, LOW);

  digitalWrite(RED_LED_PIN, HIGH);
}

void blinkRedError() {

  for (int i = 0; i < 3; i++) {

    digitalWrite(RED_LED_PIN, LOW);
    delay(150);

    digitalWrite(RED_LED_PIN, HIGH);
    delay(150);
  }
}

// ==========================================
// BUZZER CONTROL
// ==========================================

void beepStartup() {

  tone(BUZZER_PIN, 1000, 100);
  delay(150);

  tone(BUZZER_PIN, 1500, 100);
  delay(150);

  noTone(BUZZER_PIN);
}

void beepSuccess() {

  tone(BUZZER_PIN, 1200, 120);
  delay(140);

  tone(BUZZER_PIN, 1800, 180);
  delay(200);

  noTone(BUZZER_PIN);
}

void beepError() {

  for (int i = 0; i < 3; i++) {

    tone(BUZZER_PIN, 400, 150);
    delay(200);
  }

  noTone(BUZZER_PIN);
}
