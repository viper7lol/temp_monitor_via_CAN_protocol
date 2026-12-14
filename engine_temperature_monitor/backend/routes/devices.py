"""Device status, heartbeat, and event logs routes."""

from typing import Any, Dict

from fastapi import APIRouter, HTTPException, Query

from ..database import get_db
from ..models import HeartbeatIn
from ..services.device_service import get_device, list_devices, record_heartbeat
from ..services.ws_manager import ws_manager

router = APIRouter(prefix="/api", tags=["devices"])


@router.get("/devices")
def get_devices() -> Dict[str, Any]:
    with get_db() as conn:
        items = list_devices(conn)
        return {"count": len(items), "devices": items}


@router.get("/devices/{device_id}")
def get_device_detail(device_id: str) -> Dict[str, Any]:
    with get_db() as conn:
        dev = get_device(conn, device_id)
        if dev is None:
            raise HTTPException(status_code=404, detail="Không tìm thấy thiết bị.")
        return {"device": dev}


@router.post("/devices/heartbeat")
async def post_heartbeat(payload: HeartbeatIn) -> Dict[str, Any]:
    """Receive heartbeat from ESP32-S3 (distinguishes Wi-Fi online vs CAN bus timeout)."""
    with get_db() as conn:
        dev = record_heartbeat(conn, payload)
    await ws_manager.broadcast_dashboard({"type": "device_status", "device": dev})
    return {"ok": True, "device": dev}


@router.get("/events")
def get_events(limit: int = Query(default=100, ge=1, le=500)) -> Dict[str, Any]:
    with get_db() as conn:
        rows = conn.execute(
            "SELECT * FROM event_logs ORDER BY id DESC LIMIT ?", (limit,)
        ).fetchall()
        return {"count": len(rows), "events": [dict(r) for r in rows]}
