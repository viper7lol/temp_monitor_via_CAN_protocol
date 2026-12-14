"""WebSocket endpoints for live Dashboard streaming and optional ESP32 WS clients."""

import json
from fastapi import APIRouter, WebSocket, WebSocketDisconnect

from ..database import get_db, get_settings
from ..models import HeartbeatIn, TemperatureIn
from ..services.alert_service import list_alerts
from ..services.device_service import list_devices, record_heartbeat
from ..services.temperature_service import get_latest_reading, ingest_temperature
from ..services.ws_manager import ws_manager

router = APIRouter(tags=["websocket"])


@router.websocket("/ws/dashboard")
async def ws_dashboard(ws: WebSocket) -> None:
    await ws_manager.connect_dashboard(ws)
    try:
        with get_db() as conn:
            snapshot = {
                "type": "snapshot",
                "latest": get_latest_reading(conn),
                "devices": list_devices(conn),
                "active_alerts": list_alerts(conn, active_only=True, limit=20),
                "settings": get_settings(conn),
            }
        await ws.send_text(json.dumps(snapshot, ensure_ascii=False))

        while True:
            raw = await ws.receive_text()
            try:
                msg = json.loads(raw)
                if msg.get("type") == "ping":
                    await ws.send_text(json.dumps({"type": "pong"}))
            except Exception:
                pass
    except WebSocketDisconnect:
        pass
    finally:
        await ws_manager.disconnect_dashboard(ws)


@router.websocket("/ws/esp32")
async def ws_esp32(ws: WebSocket) -> None:
    """Optional WebSocket ingestion channel if ESP32 connects directly via WS."""
    await ws_manager.connect_esp32(ws)
    try:
        while True:
            raw = await ws.receive_text()
            try:
                msg = json.loads(raw)
                if msg.get("type") == "heartbeat":
                    hb = HeartbeatIn(**msg)
                    with get_db() as conn:
                        dev = record_heartbeat(conn, hb)
                    await ws_manager.broadcast_dashboard({"type": "device_status", "device": dev})
                    await ws.send_text(json.dumps({"ok": True, "type": "ack"}))
                else:
                    reading = TemperatureIn(**msg)
                    with get_db() as conn:
                        result = ingest_temperature(conn, reading)
                    if result.get("accepted"):
                        await ws_manager.broadcast_dashboard(result)
                    settings = result["settings"]
                    await ws.send_text(
                        json.dumps(
                            {
                                "ok": True,
                                "accepted": result["accepted"],
                                "warning_threshold": settings["warning_threshold"],
                            }
                        )
                    )
            except Exception as exc:
                await ws.send_text(json.dumps({"ok": False, "error": str(exc)}))
    except WebSocketDisconnect:
        pass
    finally:
        await ws_manager.disconnect_esp32(ws)
