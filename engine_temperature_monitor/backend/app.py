"""FastAPI main application entrypoint."""

import asyncio
from contextlib import asynccontextmanager
from typing import AsyncIterator

from fastapi import FastAPI
from fastapi.middleware.cors import CORSMiddleware
from fastapi.responses import FileResponse
from fastapi.staticfiles import StaticFiles

from .config import FRONTEND_DIR
from .database import get_db, get_settings, init_db
from .routes import alerts, devices, settings, temperature, ws
from .services.device_service import mark_stale_devices_offline
from .services.ws_manager import ws_manager


async def _watchdog_loop() -> None:
    """Periodically mark silent ESP32 gateways OFFLINE and notify dashboard clients."""
    while True:
        await asyncio.sleep(3.0)
        try:
            with get_db() as conn:
                cfg = get_settings(conn)
                offline_list = mark_stale_devices_offline(
                    conn, int(cfg["offline_timeout_s"])
                )
            for dev in offline_list:
                await ws_manager.broadcast_dashboard(
                    {"type": "device_status", "device": dev}
                )
        except asyncio.CancelledError:
            raise
        except Exception:
            pass


@asynccontextmanager
async def lifespan(_: FastAPI) -> AsyncIterator[None]:
    init_db()
    watchdog_task = asyncio.create_task(_watchdog_loop())
    try:
        yield
    finally:
        watchdog_task.cancel()
        await asyncio.gather(watchdog_task, return_exceptions=True)


app = FastAPI(
    title="Engine Temperature Monitor API",
    description="Hệ thống giám sát nhiệt độ động cơ S32K144 -> CAN -> ESP32-S3 -> FastAPI",
    version="1.0.0",
    lifespan=lifespan,
)

app.add_middleware(
    CORSMiddleware,
    allow_origins=["*"],
    allow_credentials=True,
    allow_methods=["*"],
    allow_headers=["*"],
)

app.include_router(temperature.router)
app.include_router(alerts.router)
app.include_router(devices.router)
app.include_router(settings.router)
app.include_router(ws.router)


@app.get("/api/health")
def health_check() -> dict:
    return {"status": "ok", "ws_clients": ws_manager.counts}


if FRONTEND_DIR.exists():
    app.mount("/static", StaticFiles(directory=str(FRONTEND_DIR)), name="static")


@app.get("/")
def serve_index() -> FileResponse:
    return FileResponse(str(FRONTEND_DIR / "index.html"))
