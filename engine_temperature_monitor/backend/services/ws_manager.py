"""Async WebSocket connection manager for dashboard browsers and optional ESP32 WS clients."""

import asyncio
import json
from typing import Any, Dict, List
from fastapi import WebSocket


class ConnectionManager:
    """Manages active WebSocket connections separated by channel."""

    def __init__(self) -> None:
        self._dashboard: List[WebSocket] = []
        self._esp32: List[WebSocket] = []
        self._lock = asyncio.Lock()

    async def connect_dashboard(self, ws: WebSocket) -> None:
        await ws.accept()
        async with self._lock:
            self._dashboard.append(ws)

    async def disconnect_dashboard(self, ws: WebSocket) -> None:
        async with self._lock:
            if ws in self._dashboard:
                self._dashboard.remove(ws)

    async def connect_esp32(self, ws: WebSocket) -> None:
        await ws.accept()
        async with self._lock:
            self._esp32.append(ws)

    async def disconnect_esp32(self, ws: WebSocket) -> None:
        async with self._lock:
            if ws in self._esp32:
                self._esp32.remove(ws)

    async def _broadcast_list(self, clients: List[WebSocket], payload: Dict[str, Any]) -> None:
        message = json.dumps(payload, ensure_ascii=False)
        async with self._lock:
            targets = list(clients)
        dead: List[WebSocket] = []
        for ws in targets:
            try:
                await ws.send_text(message)
            except Exception:
                dead.append(ws)
        if dead:
            async with self._lock:
                for ws in dead:
                    if ws in clients:
                        clients.remove(ws)

    async def broadcast_dashboard(self, payload: Dict[str, Any]) -> None:
        await self._broadcast_list(self._dashboard, payload)

    async def broadcast_esp32(self, payload: Dict[str, Any]) -> None:
        await self._broadcast_list(self._esp32, payload)

    @property
    def counts(self) -> Dict[str, int]:
        return {
            "dashboard": len(self._dashboard),
            "esp32_ws": len(self._esp32),
        }


ws_manager = ConnectionManager()
