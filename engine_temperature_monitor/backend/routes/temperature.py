"""Temperature ingestion, latest reading, history, stats, and CSV export routes."""

import csv
import io
from typing import Any, Dict, Optional

from fastapi import APIRouter, Query
from fastapi.responses import StreamingResponse

from ..database import get_db, get_settings, log_event
from ..models import TemperatureIn
from ..services.device_service import get_device
from ..services.temperature_service import (
    get_history,
    get_latest_reading,
    get_stats,
    ingest_temperature,
)
from ..services.ws_manager import ws_manager

router = APIRouter(prefix="/api/temperature", tags=["temperature"])


@router.post("")
async def post_temperature(payload: TemperatureIn) -> Dict[str, Any]:
    """Receive CAN-decoded sensor JSON from ESP32-S3 or external simulator."""
    with get_db() as conn:
        result = ingest_temperature(conn, payload)

    if result.get("accepted"):
        await ws_manager.broadcast_dashboard(result)

    settings = result["settings"]
    return {
        "accepted": result["accepted"],
        "duplicate": result["duplicate"],
        "engine_status": result.get("engine_status"),
        "alert_status": result.get("alert_status"),
        "warning_threshold": settings["warning_threshold"],
    }


@router.get("/latest")
def get_latest(device_id: Optional[str] = None) -> Dict[str, Any]:
    with get_db() as conn:
        latest = get_latest_reading(conn, device_id=device_id)
        settings = get_settings(conn)
        device = get_device(conn, device_id or (latest["device_id"] if latest else "S32K144_NODE_01"))
        return {
            "latest": latest,
            "device": device,
            "settings": settings,
        }


@router.get("/history")
def read_history(
    device_id: Optional[str] = None,
    hours: Optional[float] = Query(default=None, gt=0, le=720),
    start_time: Optional[str] = None,
    end_time: Optional[str] = None,
    status: Optional[str] = None,
    search: Optional[str] = None,
    limit: int = Query(default=300, ge=1, le=5000),
) -> Dict[str, Any]:
    with get_db() as conn:
        records = get_history(
            conn,
            device_id=device_id,
            hours=hours,
            start_time=start_time,
            end_time=end_time,
            status_filter=status,
            search=search,
            limit=limit,
        )
        return {"count": len(records), "data": records}


@router.get("/stats")
def read_stats(
    hours: float = Query(default=24.0, gt=0, le=720),
    device_id: Optional[str] = None,
) -> Dict[str, Any]:
    with get_db() as conn:
        return get_stats(conn, hours=hours, device_id=device_id)


@router.get("/export")
def export_csv(
    device_id: Optional[str] = None,
    hours: Optional[float] = Query(default=None, gt=0, le=720),
    start_time: Optional[str] = None,
    end_time: Optional[str] = None,
    status: Optional[str] = None,
    search: Optional[str] = None,
    limit: int = Query(default=5000, ge=1, le=50000),
) -> StreamingResponse:
    with get_db() as conn:
        records = get_history(
            conn,
            device_id=device_id,
            hours=hours,
            start_time=start_time,
            end_time=end_time,
            status_filter=status,
            search=search,
            limit=limit,
        )

    output = io.StringIO()
    output.write("\ufeff")  # UTF-8 BOM for Excel
    writer = csv.writer(output)
    writer.writerow(
        [
            "ID",
            "Device ID",
            "Temperature (C)",
            "Humidity (%RH)",
            "DHT Status",
            "Engine Status",
            "CAN Status",
            "Alive Cnt",
            "Sequence",
            "Timestamp",
        ]
    )
    for r in records:
        writer.writerow(
            [
                r["id"],
                r["device_id"],
                r["temperature"],
                r["humidity"] if r["humidity"] is not None else "",
                r["dht_status"],
                r["engine_status"],
                r["can_status"],
                r["alive_cnt"] if r["alive_cnt"] is not None else "",
                r["sequence"] if r["sequence"] is not None else "",
                r["created_at"],
            ]
        )

    output.seek(0)
    return StreamingResponse(
        iter([output.getvalue()]),
        media_type="text/csv; charset=utf-8",
        headers={"Content-Disposition": 'attachment; filename="engine_temperature_history.csv"'},
    )


@router.delete("/history")
def clear_history() -> Dict[str, Any]:
    with get_db() as conn:
        conn.execute("DELETE FROM temperature_records")
        conn.execute("DELETE FROM alerts")
        log_event(conn, "HISTORY_CLEARED", None, "Xoá toàn bộ lịch sử nhiệt độ và cảnh báo")
    return {"ok": True}
