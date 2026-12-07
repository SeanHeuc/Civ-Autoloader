"""One place for run logs.

Every tool that records a run writes into ``<repo>/logs/``, which is
gitignored.  The path is derived from this file, so the tools behave the same
no matter which directory they are started from.
"""
from __future__ import annotations

from pathlib import Path

# tools -> esp32 -> firmware -> packages -> civ-autoloader
ROOT = Path(__file__).resolve().parents[4]
LOG_DIR = ROOT / "logs"


def log_path(name: str) -> str:
    """Return ``logs/<name>``, creating the directory on first use."""
    LOG_DIR.mkdir(parents=True, exist_ok=True)
    return str(LOG_DIR / name)
