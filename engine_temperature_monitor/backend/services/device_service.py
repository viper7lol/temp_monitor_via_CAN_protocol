"""Device connection, CAN bus state, and heartbeat tracking."""

import sqlite3
from datetime import datetime, timezone
from typing import Any, Dict, List, Optional

from ..database import log_event, utc_now_iso
from ..models import HeartbeatIn

DHT_STATUS_LABELS: Dict[int, str] = {
    0: "OK",
    1: "NO_RESPONSE",
    2: "TIMEOUT",
    3: "CHECKSUM_ERROR",
}


def dht_label(code: int, custom: Optional[str] = None) -> str:
    if custom:
        return custom
    return DHT_STATUS_LABELS.get(code, f"UNKNOWN_{code}")


def upsert_device_state(
    conn: sqlite3.Connection,
    *,
    device_id: str,
    esp32_id: str,
    can_status: str,
    dht_status: int,
    dht_status_text: str,
    bus_state: str,
    firmware_version: Optional[str],
    rssi: Optional[int],
    lost_frames: int,
    rx_err_count: int,
    sequence: Optional[int],
    uptime_s: Optional[int],
) -> Dict[str, Any]:
    """Insert or update device record and log meaningful state changes."""
    now = utc_now_iso()
    existing = conn.execute(
        "SELECT * FROM devices WHERE device_code = ?", (device_id,)
    ).fetchone()

    fw = firmware_version or (existing["firmware_version"] if existing else "-")

    if existing is None:
        conn.execute(
            """
            INSERT INTO devices (
                device_code, device_name, esp32_id, wifi_status, can_status,
                dht_status, dht_status_text, bus_state, firmware_version, rssi,
                lost_frames, rx_err_count, last_sequence, last_uptime_s, last_seen, created_at
            ) VALUES (?, ?, ?, 'ONLINE', ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
            """,
            (
                device_id,
                f"Engine Node ({device_id})",
                esp32_id,
                can_status,
                dht_status,
                dht_status_text,
                bus_state,
                fw,
                rssi,
                lost_frames,
                rx_err_count,
                sequence,
                uptime_s,
                now,
                now,
            ),
        )
        log_event(conn, "DEVICE_REGISTERED", device_id, f"ESP32 {esp32_id} kết nối lần đầu (CAN: {can_status})")
    else:
        prev_wifi = existing["wifi_status"]
        prev_can = existing["can_status"]
        prev_dht = existing["dht_status"]

        seq_to_store = sequence if sequence is not None else existing["last_sequence"]
        up_to_store = uptime_s if uptime_s is not None else existing["last_uptime_s"]

        conn.execute(
            """
            UPDATE devices SET
                esp32_id = ?,
                wifi_status = 'ONLINE',
                can_status = ?,
                dht_status = ?,
                dht_status_text = ?,
                bus_state = ?,
                firmware_version = ?,
                rssi = COALESCE(?, rssi),
                lost_frames = ?,
                rx_err_count = ?,
                last_sequence = ?,
                last_uptime_s = ?,
                last_seen = ?
            WHERE device_code = ?
            """,
            (
                esp32_id,
                can_status,
                dht_status,
                dht_status_text,
                bus_state,
                fw,
                rssi,
                lost_frames,
                rx_err_count,
                seq_to_store,
                up_to_store,
                now,
                device_id,
            ),
        )

        if prev_wifi != "ONLINE":
            log_event(conn, "ESP32_ONLINE", device_id, f"ESP32 {esp32_id} kết nối Wi-Fi trở lại")
        if prev_can != can_status:
            log_event(conn, "CAN_STATE_CHANGE", device_id, f"Trạng thái CAN đổi: {prev_can} -> {can_status}")
        if prev_dht != dht_status:
            log_event(
                conn,
                "SENSOR_STATE_CHANGE",
                device_id,
                f"Trạng thái DHT11 đổi: {dht_label(prev_dht)} -> {dht_status_text}",
            )

    row = conn.execute("SELECT * FROM devices WHERE device_code = ?", (device_id,)).fetchone()
    return dict(row)


def record_heartbeat(conn: sqlite3.Connection, hb: HeartbeatIn) -> Dict[str, Any]:
    """Update ESP32 connectivity without fabricating valid CAN readings."""
    return upsert_device_state(
        conn,
        device_id=hb.device_id,
        esp32_id=hb.esp32_id,
        can_status=hb.can_status,
        dht_status=hb.dht_status,
        dht_status_text=dht_label(hb.dht_status),
        bus_state=hb.bus_state,
        firmware_version=hb.firmware_version,
        rssi=hb.rssi,
        lost_frames=hb.lost_frames,
        rx_err_count=hb.rx_err_count,
        sequence=None,
        uptime_s=hb.uptime_s,
    )


def mark_stale_devices_offline(conn: sqlite3.Connection, timeout_s: int) -> List[Dict[str, Any]]:
    """Mark devices OFFLINE if no data or heartbeat arrived within timeout_s."""
    rows = conn.execute("SELECT * FROM devices WHERE wifi_status = 'ONLINE'").fetchall()
    now_dt = datetime.now(timezone.utc)
    changed: List[Dict[str, Any]] = []

    for row in rows:
        last_seen = row["last_seen"]
        if not last_seen:
            continue
        try:
            seen_dt = datetime.fromisoformat(last_seen)
            if seen_dt.tzinfo is None:
                seen_dt = seen_dt.replace(tzinfo=timezone.utc)
            delta = (now_dt - seen_dt).total_seconds()
        except ValueError:
            delta = timeout_s + 1

        if delta > timeout_s:
            conn.execute(
                "UPDATE devices SET wifi_status = 'OFFLINE' WHERE device_code = ?",
                (row["device_code"],),
            )
            log_event(
                conn,
                "ESP32_OFFLINE",
                row["device_code"],
                f"Không nhận được tín hiệu từ {row['esp32_id']} quá {timeout_s}s",
            )
            updated = conn.execute(
                "SELECT * FROM devices WHERE device_code = ?", (row["device_code"],)
            ).fetchone()
            changed.append(dict(updated))
    return changed


def list_devices(conn: sqlite3.Connection) -> List[Dict[str, Any]]:
    rows = conn.execute("SELECT * FROM devices ORDER BY id ASC").fetchall()
    return [dict(r) for r in rows]


def get_device(conn: sqlite3.Connection, device_id: str) -> Optional[Dict[str, Any]]:
    row = conn.execute("SELECT * FROM devices WHERE device_code = ?", (device_id,)).fetchone()
    return dict(row) if row else None
