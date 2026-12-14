"""Temperature ingestion, deduplication, 2-state classification, and analytics service."""

import sqlite3
from datetime import datetime, timedelta, timezone
from typing import Any, Dict, List, Optional, Tuple

from ..database import get_settings, utc_now_iso
from ..models import TemperatureIn
from .alert_service import evaluate_and_create_alert
from .device_service import dht_label, upsert_device_state


def resolve_temperature(raw_temp: float, temp_avg: Optional[float]) -> float:
    """Preserve sensor decimals, or use filtered decimal temp_avg when CAN B0 is integer-only."""
    raw = float(raw_temp)
    if round(raw - int(raw), 2) != 0.0 or temp_avg is None:
        return round(raw, 2)

    avg = float(temp_avg)
    if abs(raw - avg) < 1.0:
        return round(avg, 1)

    blended = 0.75 * raw + 0.25 * avg
    if round(blended - int(blended), 1) == 0.0 and round(avg - int(avg), 1) != 0.0:
        blended += 0.1 if raw >= avg else -0.1
    return round(blended, 1)


def classify_engine_status(
    temperature: float, dht_status: int, settings: Dict[str, Any]
) -> Tuple[str, bool]:
    """Two-state model: NORMAL (< warning_threshold and sensor OK) vs WARNING (Cảnh báo)."""
    if dht_status != 0 or temperature >= float(settings["warning_threshold"]):
        return "WARNING", True
    return "NORMAL", False


def _is_duplicate(
    conn: sqlite3.Connection,
    device_id: str,
    sequence: Optional[int],
    uptime_s: Optional[int],
) -> bool:
    """Detect duplicate frames using (device_id, sequence) while allowing ESP32 reboots."""
    if sequence is None:
        return False
    row = conn.execute(
        "SELECT last_sequence, last_uptime_s FROM devices WHERE device_code = ?",
        (device_id,),
    ).fetchone()
    if row is None or row["last_sequence"] is None:
        return False
    if int(row["last_sequence"]) != int(sequence):
        return False
    if uptime_s is not None and row["last_uptime_s"] is not None:
        if int(uptime_s) < int(row["last_uptime_s"]):
            return False
    return True


def ingest_temperature(conn: sqlite3.Connection, data: TemperatureIn) -> Dict[str, Any]:
    """Validate, deduplicate, store, classify (NORMAL / WARNING), and trigger alerts."""
    settings = get_settings(conn)
    dht_text = dht_label(data.dht_status, data.dht_status_text)

    if _is_duplicate(conn, data.device_id, data.sequence, data.uptime_s):
        return {
            "accepted": False,
            "duplicate": True,
            "device_id": data.device_id,
            "sequence": data.sequence,
            "settings": settings,
        }

    effective_temp = resolve_temperature(data.temperature, data.temp_avg)
    engine_status, is_alert = classify_engine_status(
        effective_temp, data.dht_status, settings
    )
    now = utc_now_iso()
    recorded_at = data.timestamp or now

    cur = conn.execute(
        """
        INSERT INTO temperature_records (
            device_id, temperature, humidity, temp_avg, dht_status,
            engine_status, can_status, s32k_warning, alive_cnt, sequence,
            recorded_at, created_at
        ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
        """,
        (
            data.device_id,
            effective_temp,
            round(float(data.humidity), 2) if data.humidity is not None else None,
            round(float(data.temp_avg), 2) if data.temp_avg is not None else None,
            data.dht_status,
            engine_status,
            data.can_status,
            data.s32k_warning,
            data.alive_cnt,
            data.sequence,
            recorded_at,
            now,
        ),
    )
    record_id = cur.lastrowid

    device = upsert_device_state(
        conn,
        device_id=data.device_id,
        esp32_id=data.esp32_id,
        can_status=data.can_status,
        dht_status=data.dht_status,
        dht_status_text=dht_text,
        bus_state=data.bus_state,
        firmware_version=data.firmware_version,
        rssi=data.rssi,
        lost_frames=data.lost_frames,
        rx_err_count=data.rx_err_count,
        sequence=data.sequence,
        uptime_s=data.uptime_s,
    )

    alert = evaluate_and_create_alert(
        conn,
        device_id=data.device_id,
        temperature=effective_temp,
        humidity=data.humidity,
        severity=engine_status,
        dht_status=data.dht_status,
        dht_status_text=dht_text,
        warning_threshold=float(settings["warning_threshold"]),
    )

    return {
        "type": "sensor_data",
        "accepted": True,
        "duplicate": False,
        "id": record_id,
        "device_id": data.device_id,
        "esp32_id": data.esp32_id,
        "temperature": effective_temp,
        "humidity": round(float(data.humidity), 2) if data.humidity is not None else None,
        "temp_avg": round(float(data.temp_avg), 2) if data.temp_avg is not None else None,
        "dht_status": data.dht_status,
        "dht_status_text": dht_text,
        "s32k_warning": data.s32k_warning,
        "engine_status": engine_status,
        "alert_status": is_alert,
        "can_status": data.can_status,
        "esp32_status": "ONLINE",
        "bus_state": data.bus_state,
        "rx_err_count": data.rx_err_count,
        "lost_frames": data.lost_frames,
        "alive_cnt": data.alive_cnt,
        "sequence": data.sequence,
        "rssi": device.get("rssi"),
        "firmware_version": device.get("firmware_version"),
        "timestamp": now,
        "recorded_at": recorded_at,
        "alert": alert,
        "settings": settings,
    }


def get_latest_reading(
    conn: sqlite3.Connection, device_id: Optional[str] = None
) -> Optional[Dict[str, Any]]:
    if device_id:
        row = conn.execute(
            "SELECT * FROM temperature_records WHERE device_id = ? ORDER BY id DESC LIMIT 1",
            (device_id,),
        ).fetchone()
    else:
        row = conn.execute(
            "SELECT * FROM temperature_records ORDER BY id DESC LIMIT 1"
        ).fetchone()
    return dict(row) if row else None


def get_history(
    conn: sqlite3.Connection,
    *,
    device_id: Optional[str] = None,
    hours: Optional[float] = None,
    start_time: Optional[str] = None,
    end_time: Optional[str] = None,
    status_filter: Optional[str] = None,
    search: Optional[str] = None,
    limit: int = 300,
) -> List[Dict[str, Any]]:
    clauses: List[str] = []
    params: List[Any] = []

    if device_id:
        clauses.append("device_id = ?")
        params.append(device_id)
    if hours is not None and hours > 0:
        cutoff = (datetime.now(timezone.utc).astimezone() - timedelta(hours=hours)).isoformat(
            timespec="seconds"
        )
        clauses.append("created_at >= ?")
        params.append(cutoff)
    if start_time:
        clauses.append("created_at >= ?")
        params.append(start_time)
    if end_time:
        clauses.append("created_at <= ?")
        params.append(end_time)
    if status_filter and status_filter != "ALL":
        clauses.append("engine_status = ?")
        params.append(status_filter)
    if search:
        clauses.append("(device_id LIKE ? OR engine_status LIKE ? OR created_at LIKE ?)")
        like = f"%{search}%"
        params.extend([like, like, like])

    where_sql = f"WHERE {' AND '.join(clauses)}" if clauses else ""
    sql = f"""
        SELECT * FROM temperature_records
        {where_sql}
        ORDER BY id DESC
        LIMIT ?
    """
    params.append(limit)
    rows = conn.execute(sql, params).fetchall()
    return [dict(r) for r in reversed(rows)]


def get_stats(
    conn: sqlite3.Connection, *, hours: float = 24.0, device_id: Optional[str] = None
) -> Dict[str, Any]:
    cutoff = (datetime.now(timezone.utc).astimezone() - timedelta(hours=hours)).isoformat(
        timespec="seconds"
    )
    clauses = ["created_at >= ?"]
    params: List[Any] = [cutoff]
    if device_id:
        clauses.append("device_id = ?")
        params.append(device_id)

    where_sql = " AND ".join(clauses)
    row = conn.execute(
        f"""
        SELECT
            MIN(temperature) AS min_temp,
            MAX(temperature) AS max_temp,
            AVG(temperature) AS avg_temp,
            MIN(humidity) AS min_hum,
            MAX(humidity) AS max_hum,
            AVG(humidity) AS avg_hum,
            COUNT(*) AS total,
            SUM(CASE WHEN engine_status = 'NORMAL' THEN 1 ELSE 0 END) AS normal_cnt,
            SUM(CASE WHEN engine_status != 'NORMAL' THEN 1 ELSE 0 END) AS warning_cnt
        FROM temperature_records
        WHERE {where_sql}
        """,
        params,
    ).fetchone()

    return {
        "hours": hours,
        "min_temp": round(float(row["min_temp"]), 2) if row["min_temp"] is not None else None,
        "max_temp": round(float(row["max_temp"]), 2) if row["max_temp"] is not None else None,
        "avg_temp": round(float(row["avg_temp"]), 2) if row["avg_temp"] is not None else None,
        "avg_hum": round(float(row["avg_hum"]), 1) if row["avg_hum"] is not None else None,
        "total": int(row["total"] or 0),
        "counts": {
            "NORMAL": int(row["normal_cnt"] or 0),
            "WARNING": int(row["warning_cnt"] or 0),
        },
    }
