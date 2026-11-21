import cantools

# 1. Load and validate DBC syntax & bit-layout (raises error on any overlap/syntax bug)
db = cantools.database.load_file("powertrain.dbc")
print("DBC Loaded Successfully! Messages:", [msg.name for msg in db.messages])

# 2. Test decoding a simulated Powertrain_Status frame (0x100)
# Bytes: 0x14 0xA0 (5280 RPM) | 0x64 (100 km/h) | 0x02 (DECELERATING)
raw_telemetry = bytes([0x14, 0xA0, 0x64, 0x02, 0x00, 0x00, 0x00, 0x00])
decoded_status = db.decode_message(0x100, raw_telemetry)
print("Decoded 0x100:", decoded_status)

# 3. Test decoding a simulated ADAS_Target_Command frame (0x080)
# Bytes: 0x02 (AEB) | 0x41 (65 -> 6.5 m/s^2) | 0x00 (0 km/h) | 0x05 (Seq 5)
raw_command = bytes([0x02, 0x41, 0x00, 0x05, 0x00, 0x00, 0x00, 0xAB])
decoded_cmd = db.decode_message(0x080, raw_command)
print("Decoded 0x080:", decoded_cmd)