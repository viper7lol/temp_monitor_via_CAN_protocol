"""Application configuration constants and file paths."""

import os
from pathlib import Path

BASE_DIR = Path(__file__).resolve().parent.parent
DATA_DIR = BASE_DIR / "data"
FRONTEND_DIR = BASE_DIR / "frontend"
DB_PATH = Path(os.environ.get("ENGINE_MONITOR_DB", str(DATA_DIR / "engine_monitor.db")))

# Single alert threshold (°C): < 30°C -> NORMAL (Bình thường), >= 30°C -> WARNING (Cảnh báo)
DEFAULT_WARNING_THRESHOLD = 30.0
DEFAULT_OFFLINE_TIMEOUT_S = 12
