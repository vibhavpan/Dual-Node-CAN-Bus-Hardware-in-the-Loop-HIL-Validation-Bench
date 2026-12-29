#include <SPI.h>
#include <mcp_can.h>

const int CAN_CS_PIN = 5;
MCP_CAN CAN0(CAN_CS_PIN);

enum VehicleState { STATE_DRIVE, STATE_LIMIT, STATE_AEB };
VehicleState currentState = STATE_DRIVE;

float currentSpeedKmh = 10.0;
uint16_t currentRpm = 850;
uint8_t commandedTargetSpeed = 0;
float commandedDecelMs2 = 0.0;

unsigned long lastTick = 0;
const unsigned long TICK_PERIOD_MS = 100; // 10 Hz model step

uint8_t computeCRC8(const uint8_t *data, uint8_t len) {
  uint8_t crc = 0xFF;
  for (uint8_t i = 0; i < len; i++) {
    crc ^= data[i];
    for (uint8_t bit = 0; bit < 8; bit++) {
      if (crc & 0x80) {
        crc = (crc << 1) ^ 0x1D;
      } else {
        crc <<= 1;
      }
    }
  }
  return crc ^ 0xFF;
}

void setup() {
  Serial.begin(115200);

  if (CAN0.begin(MCP_ANY, CAN_500KBPS, MCP_8MHZ) == CAN_OK) {
    CAN0.setMode(MCP_NORMAL);
    Serial.println("[Node A - Powertrain ECU] MCP2515 Initialized.");
  } else {
    Serial.println("[Node A] Init Failed!");
    while (1);
  }
}

void loop() {
  // 1. Ingest High-Priority ADAS Commands (CAN ID 0x080)
  if (CAN0.checkReceive() == CAN_MSGAVAIL) {
    long unsigned int rxId = 0;
    unsigned char len = 0;
    unsigned char rxBuf[8];

    CAN0.readMsgBuf(&rxId, &len, rxBuf);

    if (rxId == 0x080 && len == 8) {
      // Validate frame integrity
      if (computeCRC8(rxBuf, 7) == rxBuf[7]) {
        uint8_t mode = rxBuf[0];
        commandedDecelMs2 = rxBuf[1] / 10.0;
        commandedTargetSpeed = rxBuf[2];

        if (mode == 0x02) {
          currentState = STATE_AEB;
          Serial.printf("[Node A] EMERGENCY BRAKING ACTIVATED! Decel: %.1f m/s^2\n", commandedDecelMs2);
        } else if (mode == 0x01) {
          currentState = STATE_LIMIT;
          Serial.printf("[Node A] SPEED LIMIT SET: %d km/h\n", commandedTargetSpeed);
        } else if (mode == 0x00) {
          currentState = STATE_DRIVE;
          Serial.println("[Node A] RESUMING NORMAL PROPULSION");
        }
      }
    }
  }

  // 2. Deterministic Drivetrain Integration & Telemetry Broadcast (10 Hz)
  if (millis() - lastTick >= TICK_PERIOD_MS) {
    lastTick = millis();
    float dt = TICK_PERIOD_MS / 1000.0;

    switch (currentState) {
      case STATE_DRIVE:
        // Gradual ramp up to cruise speed
        if (currentSpeedKmh < 140.0) {
          currentSpeedKmh += (1.8 * dt * 3.6); // 1.8 m/s^2 acceleration
        }
        break;

      case STATE_LIMIT:
        if (currentSpeedKmh > commandedTargetSpeed) {
          currentSpeedKmh -= (commandedDecelMs2 * dt * 3.6);
          if (currentSpeedKmh < commandedTargetSpeed) currentSpeedKmh = commandedTargetSpeed;
        } else if (currentSpeedKmh < commandedTargetSpeed) {
          currentSpeedKmh += (1.0 * dt * 3.6);
        }
        break;

      case STATE_AEB:
        // Apply commanded emergency deceleration
        currentSpeedKmh -= (commandedDecelMs2 * dt * 3.6);
        if (currentSpeedKmh < 0.0) currentSpeedKmh = 0.0;
        break;
    }

    // Couple Engine RPM to Drivetrain Physics: RPM = max(Idle, Speed * GearRatio)
    if (currentSpeedKmh <= 0.5) {
      currentRpm = 850; // Engine Idle
    } else {
      currentRpm = (uint16_t)(850 + (currentSpeedKmh * 42.0));
    }

    // Pack and Broadcast Telemetry on CAN ID 0x100
    uint8_t txBuf[8] = {0};
    txBuf[0] = (currentRpm >> 8) & 0xFF; // Motorola Big-Endian
    txBuf[1] = currentRpm & 0xFF;
    txBuf[2] = (uint8_t)currentSpeedKmh;
    txBuf[3] = (uint8_t)currentState;

    byte sndStat = CAN0.sendMsgBuf(0x100, 0, 8, txBuf);

    static uint8_t txTick = 0;
    if (++txTick >= 10) {
      txTick = 0;
      if (sndStat == CAN_OK) {
        Serial.printf("[Node A TX -> CAN] Speed: %.1f km/h | RPM: %d | State: %d\n", 
                      currentSpeedKmh, currentRpm, currentState);
      } else {
        Serial.printf("[Node A TX ERROR] Failed to send CAN frame. Error code: %d\n", sndStat);
      }
    }
  }
}