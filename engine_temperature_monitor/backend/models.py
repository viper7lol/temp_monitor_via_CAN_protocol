"""Pydantic request and response schemas."""

from typing import Optional
from pydantic import BaseModel, Field


class TemperatureIn(BaseModel):
    """Payload sent by ESP32-S3 (HTTP POST or WebSocket)."""

    device_id: str = Field(default="S32K144_NODE_01", min_length=1, max_length=64)
    esp32_id: str = Field(default="ESP32S3_GW_01", min_length=1, max_length=64)
    temperature: float = Field(..., ge=-40.0, le=250.0)
    humidity: Optional[float] = Field(default=None, ge=0.0, le=100.0)
    temp_avg: Optional[float] = Field(default=None, ge=-40.0, le=250.0)
    dht_status: int = Field(default=0, ge=0, le=10)
    dht_status_text: Optional[str] = Field(default=None, max_length=64)
    s32k_warning: int = Field(default=0, ge=0, le=1)
    engine_status: Optional[str] = Field(default=None, max_length=32)
    alert_status: Optional[bool] = None
    can_status: str = Field(default="CONNECTED", max_length=32)
    bus_state: str = Field(default="ACTIVE", max_length=32)
    rx_err_count: int = Field(default=0, ge=0)
    lost_frames: int = Field(default=0, ge=0)
    alive_cnt: Optional[int] = Field(default=None, ge=0, le=255)
    sequence: Optional[int] = Field(default=None, ge=0)
    rssi: Optional[int] = Field(default=None, ge=-120, le=0)
    firmware_version: Optional[str] = Field(default=None, max_length=32)
    uptime_s: Optional[int] = Field(default=None, ge=0)
    timestamp: Optional[str] = Field(default=None, max_length=64)


class HeartbeatIn(BaseModel):
    """Heartbeat payload from ESP32-S3 (sent even when CAN bus is disconnected/timed out)."""

    device_id: str = Field(default="S32K144_NODE_01", min_length=1, max_length=64)
    esp32_id: str = Field(default="ESP32S3_GW_01", min_length=1, max_length=64)
    can_status: str = Field(default="TIMEOUT", max_length=32)
    bus_state: str = Field(default="ACTIVE", max_length=32)
    rx_err_count: int = Field(default=0, ge=0)
    lost_frames: int = Field(default=0, ge=0)
    dht_status: int = Field(default=0, ge=0, le=10)
    rssi: Optional[int] = Field(default=None, ge=-120, le=0)
    firmware_version: Optional[str] = Field(default=None, max_length=32)
    uptime_s: Optional[int] = Field(default=None, ge=0)
    timestamp: Optional[str] = Field(default=None, max_length=64)


class SettingsUpdate(BaseModel):
    """Single alert threshold and ESP32 offline timeout settings."""

    warning_threshold: float = Field(default=30.0, gt=0.0, le=200.0)
    offline_timeout_s: int = Field(default=12, ge=4, le=300)
