"""System settings routes."""

from typing import Any, Dict

from fastapi import APIRouter

from ..database import get_db, get_settings, log_event, utc_now_iso
from ..models import SettingsUpdate
from ..services.ws_manager import ws_manager

router = APIRouter(prefix="/api", tags=["settings"])


@router.get("/settings")
def read_settings() -> Dict[str, Any]:
    with get_db() as conn:
        settings = get_settings(conn)
    return {"settings": settings}


@router.put("/settings")
async def update_settings(payload: SettingsUpdate) -> Dict[str, Any]:
    now = utc_now_iso()
    with get_db() as conn:
        conn.execute(
            """
            UPDATE system_settings SET
                warning_threshold = ?,
                offline_timeout_s = ?,
                updated_at = ?
            WHERE id = 1
            """,
            (
                payload.warning_threshold,
                payload.offline_timeout_s,
                now,
            ),
        )
        log_event(
            conn,
            "SETTINGS_UPDATED",
            None,
            (
                f"Cập nhật ngưỡng cảnh báo: {payload.warning_threshold}°C, "
                f"Timeout={payload.offline_timeout_s}s"
            ),
        )
        updated = get_settings(conn)

    ws_payload = {"type": "settings_updated", "settings": updated}
    await ws_manager.broadcast_dashboard(ws_payload)
    await ws_manager.broadcast_esp32(ws_payload)
    return {"ok": True, "settings": updated}
