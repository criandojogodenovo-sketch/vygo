"""Caminhos, ambiente e helpers partilhados pela suite de diagnóstico."""
from __future__ import annotations

import json
import os
import shutil
import subprocess
import sys
import time
from dataclasses import dataclass, field
from datetime import datetime, timezone
from pathlib import Path

# --- localização -------------------------------------------------------------

DIAG_ROOT = Path(__file__).resolve().parents[2]      # tools/diagnostic
REPO_ROOT = DIAG_ROOT.parents[1]                    # raiz do repo VYGO
PY_DIR = DIAG_ROOT / "python"


def utc_stamp() -> str:
    return datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%S")


def make_run_dir(tag: str | None = None) -> Path:
    """Cria reports/<timestamp>_<tag>/ e devolve o caminho.

    VYGO_REPORT_ONEDIR, se definido, reutiliza esse diretório (CI usa para
    agrupar artefactos de vários passos).
    """
    forced = os.environ.get("VYGO_REPORT_DIR")
    if forced:
        p = Path(forced)
        p.mkdir(parents=True, exist_ok=True)
        return p
    tag = (tag or os.environ.get("VYGO_DIAG_MODE") or "run").strip("/")
    p = DIAG_ROOT / "reports" / f"{utc_stamp()}_{tag}"
    p.mkdir(parents=True, exist_ok=True)
    return p


def write_json(path: Path, data) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(data, ensure_ascii=False, indent=2, sort_keys=False),
                    encoding="utf-8")


def read_json(path: Path):
    return json.loads(path.read_text(encoding="utf-8"))


def run_cmd(argv: list[str], cwd: Path | None = None, timeout: int = 300,
            check: bool = False, capture: bool = True) -> subprocess.CompletedProcess:
    try:
        return subprocess.run(
            argv, cwd=str(cwd) if cwd else None, timeout=timeout,
            text=True, capture_output=capture, check=False,
        )
    except FileNotFoundError as e:
        if check:
            raise
        return subprocess.CompletedProcess(argv, 127, "", str(e))


# --- SDK / tooling -----------------------------------------------------------

@dataclass
class SdkLayout:
    root: Path | None = None
    adb: Path | None = None
    emulator: Path | None = None
    sdkmanager: Path | None = None
    avdmanager: Path | None = None
    aapt: Path | None = None

    def present(self) -> dict:
        return {
            "ANDROID_HOME": str(self.root) if self.root else None,
            "adb": str(self.adb) if self.adb and self.adb.exists() else None,
            "emulator": str(self.emulator) if self.emulator and self.emulator.exists() else None,
            "sdkmanager": str(self.sdkmanager) if self.sdkmanager and self.sdkmanager.exists() else None,
            "avdmanager": str(self.avdmanager) if self.avdmanager and self.avdmanager.exists() else None,
            "aapt": str(self.aapt) if self.aapt and self.aapt.exists() else None,
        }


def detect_sdk() -> SdkLayout:
    root = Path(os.environ.get("ANDROID_HOME") or os.environ.get("ANDROID_SDK_ROOT")
                or (Path.home() / ".vygo" / "android-sdk"))
    lay = SdkLayout(root=root if root.exists() else None)
    if not root.exists():
        return lay

    def first_existing(*candidates: str) -> Path | None:
        for rel in candidates:
            p = root / rel
            if p.exists():
                return p
        return None

    lay.adb = first_existing("platform-tools/adb")
    lay.emulator = first_existing("emulator/emulator")
    lay.sdkmanager = first_existing(
        "cmdline-tools/latest/bin/sdkmanager",
        *[f"cmdline-tools/{d}/bin/sdkmanager"
          for d in sorted(os.listdir(root / "cmdline-tools"), reverse=True)
          if (root / "cmdline-tools" / d).is_dir()] if (root / "cmdline-tools").is_dir() else [],
    )
    lay.avdmanager = first_existing(
        "cmdline-tools/latest/bin/avdmanager",
        *[f"cmdline-tools/{d}/bin/avdmanager"
          for d in sorted(os.listdir(root / "cmdline-tools"), reverse=True)
          if (root / "cmdline-tools" / d).is_dir()] if (root / "cmdline-tools").is_dir() else [],
    )
    bt = root / "build-tools"
    if bt.is_dir():
        versions = sorted(v for v in os.listdir(bt) if (bt / v / "aapt").exists())
        if versions:
            lay.aapt = bt / versions[-1] / "aapt"
    return lay


def tool_version(path: Path | None, fallback: str = "MISSING") -> str:
    if not path or not path.exists():
        return fallback
    return str(path)


# --- logging leve para stdout da CLI ----------------------------------------

def log(level: str, msg: str) -> None:
    ts = datetime.now().strftime("%H:%M:%S")
    print(f"[{ts}] [{level}] {msg}", flush=True)


def info(m: str) -> None: log("INFO", m)
def warn(m: str) -> None: log("WARN", m)
def ok(m: str) -> None: log("OK", m)
def err(m: str) -> None: log("ERR", m)
