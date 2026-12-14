"""Standalone Python simulator acting as ESP32-S3 + S32K144 CAN node.

Usage:
    python simulator/sensor_simulator.py --mode http --url http://127.0.0.1:8000
    python simulator/sensor_simulator.py --mode ws --url ws://127.0.0.1:8000/ws/esp32
"""

import argparse
import asyncio
import json
import time
from typing import Iterator, Tuple

import httpx
import websockets


def scenario_steps() -> Iterator[Tuple[str, float, float, int]]:
    """Yield (label, temp_c, hum_rh, dht_status) following the 5-stage demo plan."""
    stages = [
        ("Giai doan 1 - Binh thuong", [(28.0, 62.0, 0), (29.0, 61.0, 0), (28.5, 62.0, 0)]),
        ("Giai doan 2 - Nhiet do tang", [(36.0, 56.0, 0), (40.0, 52.0, 0), (42.0, 50.0, 0)]),
        ("Giai doan 3 - Qua nhiet", [(46.0, 46.0, 0), (50.0, 44.0, 0), (52.0, 42.0, 0)]),
        ("Giai doan 4 - Nguy hiem", [(56.0, 39.0, 0), (60.0, 36.0, 0), (58.0, 37.0, 0)]),
        ("Giai doan 5 - Giam nhiet", [(44.0, 48.0, 0), (35.0, 55.0, 0), (32.0, 58.0, 0)]),
    ]
    while True:
        for label, points in stages:
            for temp, hum, dht in points:
                yield label, temp, hum, dht


def build_payload(seq: int, temp: float, hum: float, dht: int, start_ts: float) -> dict:
    return {
        "device_id": "S32K144_NODE_01",
        "esp32_id": "ESP32S3_SIM_01",
        "temperature": temp,
        "humidity": hum,
        "temp_avg": temp,
        "dht_status": dht,
        "dht_status_text": "OK" if dht == 0 else "NO_RESPONSE",
        "s32k_warning": 1 if temp >= 40.0 else 0,
        "can_status": "CONNECTED",
        "bus_state": "ACTIVE",
        "rx_err_count": 0,
        "lost_frames": 0,
        "alive_cnt": seq % 256,
        "sequence": seq,
        "rssi": -49,
        "firmware_version": "1.0.0-cli-sim",
        "uptime_s": int(time.monotonic() - start_ts),
    }


def run_http(base_url: str, interval: float) -> None:
    start_ts = time.monotonic()
    endpoint = f"{base_url.rstrip('/')}/api/temperature"
    with httpx.Client(timeout=5.0) as client:
        for seq, (label, temp, hum, dht) in enumerate(scenario_steps(), start=1):
            payload = build_payload(seq, temp, hum, dht, start_ts)
            try:
                res = client.post(endpoint, json=payload)
                print(f"[HTTP #{seq}] {label} | {temp:.1f}°C | {res.status_code} {res.json()}")
            except Exception as exc:
                print(f"[HTTP #{seq}] Error: {exc}")
            time.sleep(interval)


async def run_ws(ws_url: str, interval: float) -> None:
    start_ts = time.monotonic()
    async with websockets.connect(ws_url) as ws:
        for seq, (label, temp, hum, dht) in enumerate(scenario_steps(), start=1):
            payload = build_payload(seq, temp, hum, dht, start_ts)
            await ws.send(json.dumps(payload))
            reply = await ws.recv()
            print(f"[WS #{seq}] {label} | {temp:.1f}°C | reply={reply}")
            await asyncio.sleep(interval)


def main() -> None:
    parser = argparse.ArgumentParser(description="ESP32-S3 + S32K144 CAN Telemetry Simulator")
    parser.add_argument("--mode", choices=["http", "ws"], default="http")
    parser.add_argument("--url", default="http://127.0.0.1:8000")
    parser.add_argument("--interval", type=float, default=2.0)
    args = parser.parse_args()

    if args.mode == "http":
        run_http(args.url, args.interval)
    else:
        ws_url = args.url if args.url.startswith("ws") else "ws://127.0.0.1:8000/ws/esp32"
        asyncio.run(run_ws(ws_url, args.interval))


if __name__ == "__main__":
    main()
