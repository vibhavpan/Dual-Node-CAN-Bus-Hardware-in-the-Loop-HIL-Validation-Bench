# Dual-Node CAN Bus Hardware-in-the-Loop (HIL) Validation Bench

A closed-loop, dual-ECU Hardware-in-the-Loop (HIL) demonstrator built to validate ADAS actuation commands (Autonomous Emergency Braking and dynamic speed clamping) over a physical **500 kbps CAN 2.0B differential bus**.

The system bridges low-level embedded vehicle networking (ESP32, MCP2515 SPI controllers, FreeRTOS task synchronization, Vector `.dbc` framing) with an automated Python verification pipeline and a live WebSocket telemetry console.

<img width="2400" height="1792" alt="CAN Bench Workflow" src="https://github.com/user-attachments/assets/56470c38-8daa-4662-be36-f2d159ff04da" />
