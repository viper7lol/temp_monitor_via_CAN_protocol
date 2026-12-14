"""SQLite database initialization and connection helpers."""

import os
import sqlite3
from contextlib import contextmanager
from datetime import datetime, timezone
from typing import Any, Dict, Iterator

from . import config
from .config import (
    DATA_DIR,
    DEFAULT_OFFLINE_TIMEOUT_S,
    DEFAULT_WARNING_THRESHOLD,
)

SETTINGS_KEYS = (
    "warning_threshold",
    "offline_timeout_s",
    "updated_at",
)


def utc_now_iso() -> str:
    """Return current local-aware ISO timestamp truncated to seconds."""
    return datetime.now(timezone.utc).astimezone().isoformat(timespec="seconds")


def _ensure_parent_dir(db_path: str) -> None:
    if db_path != ":memory:":
        os.makedirs(os.path.dirname(os.path.abspath(db_path)), exist_ok=True)


def open_connection(db_path: str | None = None) -> sqlite3.Connection:
    """Open a configured SQLite connection."""
    target = str(db_path or config.DB_PATH)
    _ensure_parent_dir(target)
    conn = sqlite3.connect(target, check_same_thread=False, timeout=15.0)
    conn.row_factory = sqlite3.Row
    conn.execute("PRAGMA foreign_keys = ON;")
    conn.execute("PRAGMA journal_mode = WAL;")
    return conn


@contextmanager
def get_db(db_path: str | None = None) -> Iterator[sqlite3.Connection]:
    """Context manager that commits on success and always closes the connection."""
    conn = open_connection(db_path)
    try:
        yield conn
        conn.commit()
    except Exception:
        conn.rollback()
        raise
    finally:
        conn.close()


def _migrate_legacy_schema(conn: sqlite3.Connection) -> None:
    """Drop unused tables/columns and normalize historical states to NORMAL / WARNING."""
    conn.execute("DROP TABLE IF EXISTS users")
    columns = {row["name"] for row in conn.execute("PRAGMA table_info(system_settings)")}
    for legacy in ("data_mode", "refresh_interval_ms", "critical_threshold", "emergency_threshold"):
        if legacy in columns:
            try:
                conn.execute(f"ALTER TABLE system_settings DROP COLUMN {legacy}")
            except sqlite3.OperationalError:
                pass

    tables = {
        row["name"]
        for row in conn.execute("SELECT name FROM sqlite_master WHERE type='table'")
    }
    if "temperature_records" in tables:
        conn.execute(
            "UPDATE temperature_records SET engine_status = 'WARNING' WHERE engine_status != 'NORMAL'"
        )
    if "alerts" in tables:
        conn.execute("UPDATE alerts SET severity = 'WARNING' WHERE severity != 'WARNING'")


def init_db(db_path: str | None = None) -> None:
    """Create the core tables and seed default settings."""
    DATA_DIR.mkdir(parents=True, exist_ok=True)
    with get_db(db_path) as conn:
        conn.executescript(
            """
            CREATE TABLE IF NOT EXISTS devices (
                id               INTEGER PRIMARY KEY AUTOINCREMENT,
                device_code      TEXT NOT NULL UNIQUE,
                device_name      TEXT NOT NULL,
                esp32_id         TEXT NOT NULL DEFAULT 'ESP32S3_GW_01',
                wifi_status      TEXT NOT NULL DEFAULT 'OFFLINE',
                can_status       TEXT NOT NULL DEFAULT 'UNKNOWN',
                dht_status       INTEGER NOT NULL DEFAULT 0,
                dht_status_text  TEXT NOT NULL DEFAULT 'OK',
                bus_state        TEXT NOT NULL DEFAULT 'UNKNOWN',
                firmware_version TEXT NOT NULL DEFAULT '-',
                rssi             INTEGER,
                lost_frames      INTEGER NOT NULL DEFAULT 0,
                rx_err_count     INTEGER NOT NULL DEFAULT 0,
                last_sequence    INTEGER,
                last_uptime_s    INTEGER,
                last_seen        TEXT,
                created_at       TEXT NOT NULL
            );

            CREATE TABLE IF NOT EXISTS temperature_records (
                id            INTEGER PRIMARY KEY AUTOINCREMENT,
                device_id     TEXT NOT NULL,
                temperature   REAL NOT NULL,
                humidity      REAL,
                temp_avg      REAL,
                dht_status    INTEGER NOT NULL DEFAULT 0,
                engine_status TEXT NOT NULL,
                can_status    TEXT NOT NULL DEFAULT 'CONNECTED',
                s32k_warning  INTEGER NOT NULL DEFAULT 0,
                alive_cnt     INTEGER,
                sequence      INTEGER,
                recorded_at   TEXT NOT NULL,
                created_at    TEXT NOT NULL
            );

            CREATE INDEX IF NOT EXISTS idx_temp_device_time
                ON temperature_records (device_id, created_at DESC);

            CREATE INDEX IF NOT EXISTS idx_temp_status
                ON temperature_records (engine_status, created_at DESC);

            CREATE TABLE IF NOT EXISTS alerts (
                id              INTEGER PRIMARY KEY AUTOINCREMENT,
                device_id       TEXT NOT NULL,
                temperature     REAL NOT NULL,
                humidity        REAL,
                severity        TEXT NOT NULL,
                message         TEXT NOT NULL,
                acknowledged    INTEGER NOT NULL DEFAULT 0,
                acknowledged_by TEXT,
                acknowledged_at TEXT,
                created_at      TEXT NOT NULL
            );

            CREATE INDEX IF NOT EXISTS idx_alerts_ack_time
                ON alerts (acknowledged, created_at DESC);

            CREATE TABLE IF NOT EXISTS system_settings (
                id                INTEGER PRIMARY KEY CHECK (id = 1),
                warning_threshold REAL NOT NULL,
                offline_timeout_s INTEGER NOT NULL,
                updated_at        TEXT NOT NULL
            );

            CREATE TABLE IF NOT EXISTS event_logs (
                id         INTEGER PRIMARY KEY AUTOINCREMENT,
                event_type TEXT NOT NULL,
                device_id  TEXT,
                details    TEXT NOT NULL,
                created_at TEXT NOT NULL
            );

            CREATE INDEX IF NOT EXISTS idx_events_time
                ON event_logs (created_at DESC);
            """
        )

        _migrate_legacy_schema(conn)

        conn.execute(
            """
            INSERT OR IGNORE INTO system_settings (
                id, warning_threshold, offline_timeout_s, updated_at
            ) VALUES (1, ?, ?, ?)
            """,
            (
                DEFAULT_WARNING_THRESHOLD,
                DEFAULT_OFFLINE_TIMEOUT_S,
                utc_now_iso(),
            ),
        )


def get_settings(conn: sqlite3.Connection) -> Dict[str, Any]:
    """Fetch the single system_settings row as a dictionary."""
    row = conn.execute("SELECT * FROM system_settings WHERE id = 1").fetchone()
    if row is None:
        return {
            "warning_threshold": DEFAULT_WARNING_THRESHOLD,
            "offline_timeout_s": DEFAULT_OFFLINE_TIMEOUT_S,
            "updated_at": utc_now_iso(),
        }
    data = dict(row)
    return {key: data[key] for key in SETTINGS_KEYS if key in data}


def log_event(conn: sqlite3.Connection, event_type: str, device_id: str | None, details: str) -> None:
    """Append an operational event to event_logs."""
    conn.execute(
        "INSERT INTO event_logs (event_type, device_id, details, created_at) VALUES (?, ?, ?, ?)",
        (event_type, device_id, details, utc_now_iso()),
    )
