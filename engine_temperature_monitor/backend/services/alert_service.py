"""Alert evaluation, persistence, and acknowledgement service (2-state model)."""

import sqlite3
from typing import Any, Dict, List, Optional

from ..database import log_event, utc_now_iso


def evaluate_and_create_alert(
    conn: sqlite3.Connection,
    *,
    device_id: str,
    temperature: float,
    humidity: Optional[float],
    severity: str,
    dht_status: int,
    dht_status_text: str,
    warning_threshold: float,
) -> Optional[Dict[str, Any]]:
    """Create a WARNING alert when abnormal and no active unacknowledged alert is open."""
    if severity == "NORMAL":
        return None

    latest_active = conn.execute(
        """
        SELECT * FROM alerts
        WHERE device_id = ? AND acknowledged = 0
        ORDER BY id DESC LIMIT 1
        """,
        (device_id,),
    ).fetchone()

    if latest_active is not None:
        return None

    if dht_status != 0:
        message = f"Cảnh báo lỗi cảm biến DHT11 trên S32K144 ({dht_status_text})"
    else:
        message = f"Cảnh báo nhiệt độ vượt ngưỡng ({temperature:.1f}°C ≥ {warning_threshold:.1f}°C)"

    now = utc_now_iso()
    cur = conn.execute(
        """
        INSERT INTO alerts (
            device_id, temperature, humidity, severity, message, acknowledged, created_at
        ) VALUES (?, ?, ?, 'WARNING', ?, 0, ?)
        """,
        (device_id, temperature, humidity, message, now),
    )
    alert_id = cur.lastrowid
    log_event(conn, "ALERT_WARNING", device_id, message)
    row = conn.execute("SELECT * FROM alerts WHERE id = ?", (alert_id,)).fetchone()
    return dict(row) if row else None


def list_alerts(
    conn: sqlite3.Connection,
    *,
    active_only: bool = False,
    limit: int = 100,
) -> List[Dict[str, Any]]:
    if active_only:
        rows = conn.execute(
            "SELECT * FROM alerts WHERE acknowledged = 0 ORDER BY id DESC LIMIT ?",
            (limit,),
        ).fetchall()
    else:
        rows = conn.execute(
            "SELECT * FROM alerts ORDER BY id DESC LIMIT ?",
            (limit,),
        ).fetchall()
    return [dict(r) for r in rows]


def acknowledge_alert(
    conn: sqlite3.Connection, alert_id: int, username: str
) -> Optional[Dict[str, Any]]:
    existing = conn.execute("SELECT * FROM alerts WHERE id = ?", (alert_id,)).fetchone()
    if existing is None:
        return None

    now = utc_now_iso()
    conn.execute(
        """
        UPDATE alerts
        SET acknowledged = 1, acknowledged_by = ?, acknowledged_at = ?
        WHERE id = ?
        """,
        (username, now, alert_id),
    )
    log_event(
        conn,
        "ALERT_ACKNOWLEDGED",
        existing["device_id"],
        f"Cảnh báo #{alert_id} đã được xác nhận",
    )
    updated = conn.execute("SELECT * FROM alerts WHERE id = ?", (alert_id,)).fetchone()
    return dict(updated) if updated else None
