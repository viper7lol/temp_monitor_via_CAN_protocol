"""Automated tests for the FastAPI backend (2-state model: NORMAL & WARNING, 30°C threshold)."""

import sqlite3
import sys
from pathlib import Path

import pytest
from fastapi.testclient import TestClient

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))


@pytest.fixture()
def client(tmp_path: Path):
    from backend import config
    from backend.app import app

    config.DB_PATH = tmp_path / "test_monitor.db"

    with TestClient(app) as c:
        yield c


def test_health_and_frontend_served(client: TestClient):
    res = client.get("/api/health")
    assert res.status_code == 200
    assert res.json()["status"] == "ok"

    home = client.get("/")
    assert home.status_code == 200
    assert "ENGINE MONITOR" in home.text
    for removed in ("loginModal", "data-sim", "createUserForm", "authActionBtn", "setCrit", "setEmerg"):
        assert removed not in home.text
    assert "alarmPopup" in home.text
    assert "bellBtn" in home.text


def test_auth_and_simulator_routes_removed(client: TestClient):
    assert client.post("/api/auth/login", json={"username": "a", "password": "b"}).status_code == 404
    assert client.get("/api/auth/users").status_code == 404
    assert client.post("/api/simulator/scenario", json={"scenario": "auto"}).status_code == 404


def test_two_state_classification_dedup_and_reboot(client: TestClient):
    base_payload = {
        "device_id": "S32K144_NODE_01",
        "esp32_id": "ESP32S3_GW_01",
        "temperature": 27.5,
        "humidity": 62,
        "dht_status": 0,
        "can_status": "CONNECTED",
        "alive_cnt": 1,
        "sequence": 1,
        "uptime_s": 10,
        "rssi": -55,
    }

    # Below 30°C -> NORMAL
    r1 = client.post("/api/temperature", json=base_payload)
    assert r1.status_code == 200
    body1 = r1.json()
    assert body1["accepted"] is True
    assert body1["engine_status"] == "NORMAL"
    assert body1["alert_status"] is False
    assert body1["warning_threshold"] == 30.0
    assert "critical_threshold" not in body1
    assert "emergency_threshold" not in body1

    # Duplicate sequence ignored
    r_dup = client.post("/api/temperature", json={**base_payload, "uptime_s": 12})
    assert r_dup.json()["accepted"] is False
    assert r_dup.json()["duplicate"] is True

    # ESP32 rebooted -> uptime_s drops -> accepted
    r_reboot = client.post("/api/temperature", json={**base_payload, "uptime_s": 2})
    assert r_reboot.json()["accepted"] is True

    # 29.9°C -> still NORMAL (< 30°C)
    r_299 = client.post("/api/temperature", json={**base_payload, "temperature": 29.9, "sequence": 2})
    assert r_299.json()["engine_status"] == "NORMAL"
    assert r_299.json()["alert_status"] is False

    # 30.0°C and 45.0°C -> both WARNING (only 2 states!)
    r_30 = client.post("/api/temperature", json={**base_payload, "temperature": 30.0, "sequence": 3})
    assert r_30.json()["engine_status"] == "WARNING"
    assert r_30.json()["alert_status"] is True

    r_45 = client.post("/api/temperature", json={**base_payload, "temperature": 45.0, "sequence": 4})
    assert r_45.json()["engine_status"] == "WARNING"
    assert r_45.json()["alert_status"] is True

    # Sensor fault -> also maps into WARNING (Cảnh báo)
    r_fault = client.post(
        "/api/temperature",
        json={**base_payload, "temperature": 26.0, "dht_status": 1, "sequence": 5},
    )
    assert r_fault.json()["engine_status"] == "WARNING"
    assert r_fault.json()["alert_status"] is True

    stats = client.get("/api/temperature/stats").json()
    assert set(stats["counts"].keys()) == {"NORMAL", "WARNING"}


def test_decimal_temperature_resolution_with_30c_threshold(client: TestClient):
    # Direct decimal from DLC=6
    client.post(
        "/api/temperature",
        json={"device_id": "S32K144_NODE_01", "temperature": 26.4, "temp_avg": 26.2, "sequence": 1},
    )
    assert client.get("/api/temperature/latest").json()["latest"]["temperature"] == 26.4

    # Legacy integer B0 + decimal temp_avg
    client.post(
        "/api/temperature",
        json={"device_id": "S32K144_NODE_01", "temperature": 27, "temp_avg": 27.6, "sequence": 2},
    )
    assert client.get("/api/temperature/latest").json()["latest"]["temperature"] == 27.6

    # Rapid spike above 30°C while EMA lags -> crosses 30°C immediately as WARNING
    r_spike = client.post(
        "/api/temperature",
        json={"device_id": "S32K144_NODE_01", "temperature": 31, "temp_avg": 27.8, "sequence": 3},
    )
    assert r_spike.json()["engine_status"] == "WARNING"
    latest = client.get("/api/temperature/latest").json()["latest"]
    assert latest["temperature"] >= 30.0
    assert latest["temperature"] % 1 != 0.0


def test_heartbeat_distinguishes_wifi_online_vs_can_timeout(client: TestClient):
    res = client.post(
        "/api/devices/heartbeat",
        json={
            "device_id": "S32K144_NODE_01",
            "esp32_id": "ESP32S3_GW_01",
            "can_status": "TIMEOUT",
            "bus_state": "ACTIVE",
            "rx_err_count": 2,
            "lost_frames": 4,
            "rssi": -61,
            "firmware_version": "1.2.0-idf6.1",
            "uptime_s": 40,
        },
    )
    assert res.status_code == 200
    dev = res.json()["device"]
    assert dev["wifi_status"] == "ONLINE"
    assert dev["can_status"] == "TIMEOUT"


def test_alert_ack_single_threshold_settings_and_clear(client: TestClient):
    client.post(
        "/api/temperature",
        json={"device_id": "S32K144_NODE_01", "temperature": 31.4, "sequence": 10},
    )
    alerts = client.get("/api/alerts/active").json()["alerts"]
    assert len(alerts) == 1
    assert alerts[0]["severity"] == "WARNING"
    alert_id = alerts[0]["id"]

    ack = client.post(f"/api/alerts/{alert_id}/acknowledge")
    assert ack.status_code == 200
    assert ack.json()["alert"]["acknowledged"] == 1

    put = client.put("/api/settings", json={"warning_threshold": 32.0, "offline_timeout_s": 15})
    assert put.status_code == 200
    settings = client.get("/api/settings").json()["settings"]
    assert settings["warning_threshold"] == 32.0
    assert settings["offline_timeout_s"] == 15
    assert "critical_threshold" not in settings
    assert "emergency_threshold" not in settings

    bad = client.put("/api/settings", json={"warning_threshold": -5, "offline_timeout_s": 12})
    assert bad.status_code == 422

    assert client.delete("/api/temperature/history").status_code == 200
    assert client.get("/api/temperature/history").json()["count"] == 0


def test_legacy_database_is_migrated_to_two_states(tmp_path: Path):
    from backend import config, database

    db_file = tmp_path / "legacy.db"
    conn = sqlite3.connect(db_file)
    conn.executescript(
        """
        CREATE TABLE users (id INTEGER PRIMARY KEY, username TEXT);
        CREATE TABLE system_settings (
            id INTEGER PRIMARY KEY CHECK (id = 1),
            warning_threshold REAL NOT NULL,
            critical_threshold REAL NOT NULL,
            emergency_threshold REAL NOT NULL,
            offline_timeout_s INTEGER NOT NULL,
            updated_at TEXT NOT NULL
        );
        INSERT INTO system_settings VALUES (1, 30.0, 40.0, 50.0, 12, 'x');
        CREATE TABLE temperature_records (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            device_id TEXT NOT NULL,
            temperature REAL NOT NULL,
            humidity REAL,
            temp_avg REAL,
            dht_status INTEGER NOT NULL DEFAULT 0,
            engine_status TEXT NOT NULL,
            can_status TEXT NOT NULL DEFAULT 'CONNECTED',
            s32k_warning INTEGER NOT NULL DEFAULT 0,
            alive_cnt INTEGER,
            sequence INTEGER,
            recorded_at TEXT NOT NULL,
            created_at TEXT NOT NULL
        );
        INSERT INTO temperature_records
            (device_id, temperature, engine_status, recorded_at, created_at)
        VALUES ('S32K144_NODE_01', 35.0, 'CRITICAL', 'x', 'x');
        """
    )
    conn.commit()
    conn.close()

    config.DB_PATH = db_file
    database.init_db()
    with database.get_db() as c:
        settings = database.get_settings(c)
        rec = c.execute("SELECT engine_status FROM temperature_records").fetchone()
    assert settings["warning_threshold"] == 30.0
    assert "critical_threshold" not in settings
    assert rec["engine_status"] == "WARNING"


def test_websocket_dashboard_and_esp32_channels(client: TestClient):
    with client.websocket_connect("/ws/dashboard") as ws_dash:
        snap = ws_dash.receive_json()
        assert snap["type"] == "snapshot"
        assert snap["settings"]["warning_threshold"] == 30.0

        with client.websocket_connect("/ws/esp32") as ws_esp:
            ws_esp.send_json(
                {
                    "device_id": "S32K144_NODE_01",
                    "temperature": 31.2,
                    "humidity": 55,
                    "dht_status": 0,
                    "sequence": 99,
                }
            )
            esp_ack = ws_esp.receive_json()
            assert esp_ack["ok"] is True
            assert esp_ack["warning_threshold"] == 30.0
            assert "critical_threshold" not in esp_ack

        live_msg = ws_dash.receive_json()
        assert live_msg["type"] == "sensor_data"
        assert live_msg["temperature"] == 31.2
        assert live_msg["engine_status"] == "WARNING"
