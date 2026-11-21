import json
import time
import csv
from datetime import datetime
import websocket

GATEWAY_URL = "ws://YOUR_IP_ADDRESS"

def run_automated_validation():
    timestamp_str = datetime.now().strftime("%Y%m%d_%H%M%S")
    csv_filename = f"hil_test_log_{timestamp_str}.csv"

    print(f"[INIT] Connecting to HIL Gateway: {GATEWAY_URL}")
    try:
        ws = websocket.create_connection(GATEWAY_URL, timeout=5)
    except Exception as e:
        print(f"[ERROR] Connection failed: {e}")
        return

    trace_records = []
    baseline_speed = 0

    print("\n[PHASE 1] Recording baseline telemetry (10 cycles)...")
    for _ in range(10):
        t_now = time.time()
        telemetry = json.loads(ws.recv())
        baseline_speed = telemetry["speed"]
        trace_records.append({
            "timestamp": round(t_now, 4),
            "event": "BASELINE",
            "speed": telemetry["speed"],
            "rpm": telemetry["rpm"],
            "state": telemetry["state"]
        })
        print(f"  -> Speed: {telemetry['speed']} km/h | RPM: {telemetry['rpm']} | State: {telemetry['state']}")
        time.sleep(0.05)

    print("\n[PHASE 2] Injecting AEB Command (CAN ID 0x080)...")
    t_command_sent = time.time()
    ws.send("AEB")
    trace_records.append({
        "timestamp": round(t_command_sent, 4),
        "event": "CMD_AEB_INJECTED",
        "speed": baseline_speed,
        "rpm": trace_records[-1]["rpm"],
        "state": trace_records[-1]["state"]
    })

    print("\n[PHASE 3] Monitoring deceleration trajectory...")
    t_first_decel = None
    t_full_stop = None
    final_speed = -1
    final_rpm = 0
    MAX_TIMEOUT_SECONDS = 8.0
    t_phase3_start = time.time()

    while (time.time() - t_phase3_start) < MAX_TIMEOUT_SECONDS:
        t_now = time.time()
        telemetry = json.loads(ws.recv())
        speed = telemetry["speed"]
        rpm = telemetry["rpm"]
        state = telemetry["state"]

        trace_records.append({
            "timestamp": round(t_now, 4),
            "event": "DECEL_TRACKING",
            "speed": speed,
            "rpm": rpm,
            "state": state
        })
        print(f"  [DECEL] Speed: {speed} km/h | RPM: {rpm} | State: {state}")

        if t_first_decel is None and speed < baseline_speed:
            t_first_decel = t_now

        if speed == 0:
            t_full_stop = t_now
            final_speed = speed
            final_rpm = rpm
            break

    # Calculate Verification Metrics
    response_latency_ms = round((t_first_decel - t_command_sent) * 1000, 1) if t_first_decel else -1
    total_stopping_time_s = round(t_full_stop - t_command_sent, 2) if t_full_stop else -1

    # Teardown
    ws.send("RESUME")
    ws.close()

    # Write CSV Report to Disk
    with open(csv_filename, mode="w", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=["timestamp", "event", "speed", "rpm", "state"])
        writer.writeheader()
        writer.writerows(trace_records)

    print(f"\n[REPORT GENERATED] Saved telemetry trace to '{csv_filename}'")
    print("================ VALIDATION RESULTS ================")
    print(f" Initial Road Speed        : {baseline_speed} km/h")
    print(f" Actuation Response Latency: {response_latency_ms} ms")
    print(f" Total Stopping Time       : {total_stopping_time_s} s")
    print(f" Final Speed Verified (0)  : {'PASS' if final_speed == 0 else 'FAIL'} ({final_speed} km/h)")
    print(f" Idle RPM Verified (850)   : {'PASS' if final_rpm == 850 else 'FAIL'} ({final_rpm} RPM)")
    print("====================================================")

if __name__ == "__main__":
    run_automated_validation()