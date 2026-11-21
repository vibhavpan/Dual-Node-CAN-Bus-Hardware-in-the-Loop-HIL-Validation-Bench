#include <WiFi.h>
#include <WebSocketsServer.h>
#include <SPI.h>
#include <mcp_can.h>

const char* ssid     = "BAAP";
const char* password = "Vinod@1971";

const int CAN_CS_PIN = 5;
MCP_CAN CAN0(CAN_CS_PIN);
WebSocketsServer webSocket(81);

struct AdasCommand {
  uint8_t mode;
  uint8_t decel_raw;
  uint8_t target_speed;
  uint8_t seq;
};

QueueHandle_t adasCommandQueue = NULL;
uint8_t globalSeqCounter = 0;

// SAE J1850 CRC-8 (Polynomial 0x1D)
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

void webSocketEvent(uint8_t num, WStype_t type, uint8_t * payload, size_t length) {
  switch (type) {
    case WStype_CONNECTED: {
      IPAddress ip = webSocket.remoteIP(num);
      Serial.printf("[Node B WS] Browser CONNECTED from %s\n", ip.toString().c_str());
      break;
    }
    case WStype_DISCONNECTED:
      Serial.printf("[Node B WS] Browser DISCONNECTED (Client #%u)\n", num);
      break;
    case WStype_TEXT: {
      String msg = String((char*)payload);
      Serial.printf("[Node B WS] Command Received from Browser: %s\n", msg.c_str());
      AdasCommand cmd = {0, 0, 0, 0};

      if (msg.indexOf("AEB") >= 0) {
        cmd.mode = 0x02;
        cmd.decel_raw = 65;
        cmd.target_speed = 0;
      } else if (msg.indexOf("LIMIT") >= 0) {
        cmd.mode = 0x01;
        cmd.decel_raw = 25;
        int idx = msg.indexOf("val:");
        cmd.target_speed = (idx >= 0) ? msg.substring(idx + 4).toInt() : 50;
      } else if (msg.indexOf("RESUME") >= 0) {
        cmd.mode = 0x00;
        cmd.decel_raw = 0;
        cmd.target_speed = 0;
      }

      cmd.seq = (globalSeqCounter++) & 0x0F;
      xQueueSend(adasCommandQueue, &cmd, 0);
      break;
    }
  }
}

void setup() {
  Serial.begin(115200);

  adasCommandQueue = xQueueCreate(10, sizeof(AdasCommand));

  WiFi.begin(ssid, password);
  Serial.print("[Node B] Connecting to Wi-Fi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.print("\n[Node B] Connected! IP: ");
  Serial.println(WiFi.localIP());

  webSocket.begin();
  webSocket.onEvent(webSocketEvent);

  if (CAN0.begin(MCP_ANY, CAN_500KBPS, MCP_8MHZ) == CAN_OK) {
    CAN0.setMode(MCP_NORMAL);
    Serial.println("[Node B] MCP2515 Initialized Successfully.");
  } else {
    Serial.println("[Node B] MCP2515 Init Failed!");
    while (1);
  }
}

void loop() {
  webSocket.loop();

  // 1. Thread-safe SPI Transmission (Uplink: Web -> CAN 0x080)
  AdasCommand txCmd;
  if (xQueueReceive(adasCommandQueue, &txCmd, 0) == pdTRUE) {
    uint8_t txBuf[8] = {0};
    txBuf[0] = txCmd.mode;
    txBuf[1] = txCmd.decel_raw;
    txBuf[2] = txCmd.target_speed;
    txBuf[3] = txCmd.seq;
    txBuf[7] = computeCRC8(txBuf, 7);

    CAN0.sendMsgBuf(0x080, 0, 8, txBuf);
    Serial.printf("[Node B -> CAN 0x080] Mode: 0x%02X | Decel: %d | Target: %d km/h | Seq: %d\n",
                  txCmd.mode, txCmd.decel_raw, txCmd.target_speed, txCmd.seq);
  }

  // 2. Thread-safe SPI Reception (Downlink: CAN 0x100 -> Web)
  if (CAN0.checkReceive() == CAN_MSGAVAIL) {
    long unsigned int rxId = 0;
    unsigned char len = 0;
    unsigned char rxBuf[8];

    CAN0.readMsgBuf(&rxId, &len, rxBuf);

    if (rxId == 0x100 && len >= 4) {
      uint16_t rpm = (rxBuf[0] << 8) | rxBuf[1];
      uint8_t speed = rxBuf[2];
      uint8_t state = rxBuf[3];

      // Heartbeat: print once every 10 frames (1 second)
      static uint8_t rxTick = 0;
      if (++rxTick >= 10) {
        rxTick = 0;
        Serial.printf("[Node B RX from CAN] Speed: %d km/h | RPM: %d | State: %d\n", speed, rpm, state);
      }

      char json[96];
      snprintf(json, sizeof(json), "{\"speed\":%d,\"rpm\":%d,\"state\":%d}", speed, rpm, state);
      webSocket.broadcastTXT(json);
    }
  }
}