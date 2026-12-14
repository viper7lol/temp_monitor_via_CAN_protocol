"""Alerts query and acknowledgement routes."""

from typing import Any, Dict

from fastapi import APIRouter, HTTPException, Query

from ..database import get_db
from ..services.alert_service import acknowledge_alert, list_alerts
from ..services.ws_manager import ws_manager

router = APIRouter(prefix="/api/alerts", tags=["alerts"])


@router.get("")
def get_alerts(limit: int = Query(default=100, ge=1, le=1000)) -> Dict[str, Any]:
    with get_db() as conn:
        items = list_alerts(conn, active_only=False, limit=limit)
        return {"count": len(items), "alerts": items}


@router.get("/active")
def get_active_alerts(limit: int = Query(default=50, ge=1, le=500)) -> Dict[str, Any]:
    with get_db() as conn:
        items = list_alerts(conn, active_only=True, limit=limit)
        return {"count": len(items), "alerts": items}


@router.post("/{alert_id}/acknowledge")
async def ack_alert(alert_id: int) -> Dict[str, Any]:
    with get_db() as conn:
        updated = acknowledge_alert(conn, alert_id, "dashboard")
        if updated is None:
            raise HTTPException(status_code=404, detail="Không tìm thấy cảnh báo.")

    await ws_manager.broadcast_dashboard({"type": "alert_acknowledged", "alert": updated})
    return {"ok": True, "alert": updated}
