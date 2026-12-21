"""Inventário do ambiente (comando `doctor`).

Regista factos mensuráveis sobre CPU virtualização, memória, disco, SDK e
dispositivos ADB. Não infere "o emulador funciona" — só apresenta pré-requisitos.
"""
from __future__ import annotations

import json
import os
import platform
import shutil
from pathlib import Path

from . import common


def _cpu_flags() -> list[str]:
    try:
        text = Path("/proc/cpuinfo").read_text(errors="ignore")
        flags: set[str] = set()
        for line in text.splitlines():
            if line.lower().startswith("flags"):
                flags.update(line.split(":", 1)[1].split())
        return sorted(flags)
    except OSError:
        return []


def _mem() -> dict:
    info = {}
    try:
        lines = Path("/proc/meminfo").read_text().splitlines()
        for line in lines:
            k, _, rest = line.partition(":")
            val = rest.strip().split()[0]
            info[k] = int(val) * 1024  # bytes
    except OSError:
        pass
    return info


def _disk(path: Path) -> dict:
    try:
        st = os.statvfs(str(path))
        return {
            "path": str(path),
            "total_bytes": st.f_blocks * st.f_frsize,
            "avail_bytes": st.f_bavail * st.f_frsize,
        }
    except OSError:
        return {"path": str(path), "error": "statvfs indisponível"}


def _tool(name: str) -> dict:
    p = shutil.which(name)
    return {"name": name, "available": bool(p), "path": p}


def _kvm() -> dict:
    kvm = Path("/dev/kvm")
    info = {"device": str(kvm), "exists": kvm.exists(), "readable": False,
            "writable": False, "conclusion": "BLOCKED"}
    if kvm.exists():
        info["readable"] = os.access(kvm, os.R_OK)
        info["writable"] = os.access(kvm, os.W_OK)
        info["conclusion"] = "READY" if info["readable"] and info["writable"] else "PERMISSION_DENIED"
    else:
        flags = _cpu_flags()
        # vmx/svm indicam suporte na CPU do hospedeiro; no convidado sem
        # /dev/kvm a aceleração nested não está exposta.
        info["cpu_vmx"] = "vmx" in flags
        info["cpu_svm"] = "svm" in flags
        info["kvm_guest_flag"] = "kvm" in " ".join(flags)
        info["conclusion"] = "NO_KVM_DEVICE"
    return info


def _adb_devices(sdk: common.SdkLayout) -> list[dict]:
    if not sdk.adb:
        return []
    r = common.run_cmd([str(sdk.adb), "devices", "-l"], timeout=15)
    out = (r.stdout or "").splitlines()[1:]
    devices = []
    for line in out:
        parts = line.split()
        if len(parts) >= 2 and parts[1] in ("device", "emulator"):
            entry = {"serial": parts[0], "state": parts[1]}
            for kv in parts[2:]:
                if "=" in kv:
                    k, v = kv.split("=", 1)
                    entry[k] = v
            devices.append(entry)
    return devices


def _apk_candidates() -> list[str]:
    out = []
    for rel in ("android/app/build/outputs/apk/debug/app-debug.apk",
                "apk/vygo-editor-debug.apk", "download/vygo-editor-debug.apk"):
        p = common.REPO_ROOT / rel
        if p.exists():
            out.append(str(p))
    return out


def _physical_feasibility(sdk: common.SdkLayout, devices: list[dict]) -> dict:
    if not sdk.adb:
        return {"verdict": "SDK_INCOMPLETO",
                "note": "adb ausente; instale platform-tools (ou ANDROID_HOME)."}
    if devices:
        return {"verdict": "READY", "devices": devices,
                "note": "Telemóvel em ADB; usar --mode physical."}
    return {"verdict": "NO_DEVICE_CONNECTED",
            "note": "adb presente mas sem dispositivo: ligar telemóvel com depuração USB."}


def collect() -> dict:
    sdk = common.detect_sdk()
    devices = _adb_devices(sdk)
    mem = _mem()
    gb = 1024 ** 3
    return {
        "generated_at": common.datetime.now(common.datetime.now().astimezone().tzinfo).isoformat(),
        "host": {
            "system": platform.system(),
            "release": platform.release(),
            "machine": platform.machine(),
            "python": platform.python_version(),
            "cpu_count_logical": os.cpu_count(),
            "kvm": _kvm(),
            "memory": {
                "total_bytes": mem.get("MemTotal"),
                "available_bytes": mem.get("MemAvailable"),
                "total_human": f"{mem.get('MemTotal', 0)/gb:.2f} GiB",
                "available_human": f"{mem.get('MemAvailable', 0)/gb:.2f} GiB",
            },
            "disk_home": _disk(Path.home()),
            "disk_root": _disk(Path("/")),
        },
        "tools": {
            name: _tool(name) for name in
            ("adb", "sdkmanager", "avdmanager", "emulator", "qemu-system-x86_64",
             "qemu-system-aarch64", "java", "cmake", "ninja", "unzip", "zip",
             "curl", "python3", "readelf", "nm", "aapt")
        },
        "sdk": sdk.present(),
        "adb_devices": devices,
        "apk_candidates": _apk_candidates(),
        "feasibility": _feasibility(sdk, devices),
    }


def _feasibility(sdk: common.SdkLayout, devices: list[dict] | None = None) -> dict:
    kvm = _kvm()
    mem = _mem()
    needs_kvm = kvm["conclusion"] != "READY"
    ram_ok = (mem.get("MemAvailable", 0) or 0) >= 2 * 1024 ** 3
    sdk_ok = bool(sdk.adb and sdk.emulator and sdk.sdkmanager)
    return {
        "local_emulator_x86_64": {
            "kvm_ready": kvm["conclusion"] == "READY",
            "ram_ge_2GiB": ram_ok,
            "sdk_complete": sdk_ok,
            "verdict": "READY" if (not needs_kvm and ram_ok and sdk_ok)
                       else "BLOCKED",
            "blockers": [
                b for b, ok in (
                    ("/dev/kvm indisponível (emulador x86_64 sem KVM não é viável em CI/PC fracos)",
                     kvm["conclusion"] != "READY"),
                    ("memória disponível < 2 GiB para AVD", not ram_ok),
                    ("Android SDK incompleto (adb/emulator/sdkmanager)", not sdk_ok),
                ) if ok
            ],
        },
        "physical_adb_device": _physical_feasibility(sdk, devices),
        "static_apk_analysis": {"verdict": "READY",
            "note": "Gate offline do APK (DT_NEEDED, símbolos, ABI) não necessita de dispositivo."},
    }


def render_doctor(inv: dict) -> str:
    host = inv["host"]; fe = inv["feasibility"]
    lines = ["== VYGO Android Diagnostic — inventory (doctor) ==", ""]
    lines.append(f"SO      : {host['system']} {host['release']} ({host['machine']})")
    lines.append(f"Python  : {host['python']}  · CPUs lógicas: {host['cpu_count_logical']}")
    lines.append(f"KVM     : {host['kvm']['conclusion']}  ({host['kvm']})")
    mem = host["memory"]
    lines.append(f"RAM     : total {mem.get('total_human')} · disponível {mem.get('available_human')}")
    lines.append(f"Disco home: {host['disk_home'].get('avail_bytes',0)/1024**3:.1f} GiB livres")
    lines.append("")
    lines.append("Ferramentas:")
    for name, t in inv["tools"].items():
        mark = "OK " if t["available"] else "-- "
        lines.append(f"  {mark}{name:<22} {t['path'] or ''}")
    lines.append("")
    lines.append("SDK:")
    for k, v in inv["sdk"].items():
        lines.append(f"  {k:<14} {v or '(ausente)'}")
    lines.append("")
    lines.append("Dispositivos ADB:")
    if inv["adb_devices"]:
        for d in inv["adb_devices"]:
            lines.append(f"  {d}")
    else:
        lines.append("  (nenhum)")
    lines.append("")
    lines.append("Viabilidade:")
    for k, v in fe.items():
        lines.append(f"  {k:<24} {v['verdict']}")
        for b in v.get("blockers", []):
            lines.append(f"      - {b}")
    lines.append("")
    lines.append("APK candidatos:")
    lines.extend(f"  - {a}" for a in inv["apk_candidates"]) or ["  (nenhum)"]
    return "\n".join(lines)


def main() -> int:
    inv = collect()
    out_dir = common.make_run_dir("doctor")
    common.write_json(out_dir / "doctor.json", inv)
    print(render_doctor(inv))
    print(f"\n[doctor.json] {out_dir / 'doctor.json'}")
    return 0
