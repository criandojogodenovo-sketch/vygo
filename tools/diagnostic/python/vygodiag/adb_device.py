"""Camada ADB: dispositivo físico ou emulador (secções 2-5 do 5B.4).

Todas as funções degradam com estado explícito (SKIPPED/razão) em vez de
lançar erro inesperado; o relatório nunca omite que um passo não correu.
"""
from __future__ import annotations

import os
import re
import subprocess
import time
from dataclasses import dataclass, field
from pathlib import Path

from . import common

PKG = "com.vygo.engine"
ACTIVITY = f"{PKG}/.MainActivity"


class DeviceUnavailable(RuntimeError):
    pass


@dataclass
class Device:
    serial: str
    sdk: common.SdkLayout
    mode: str = "physical"          # physical | emulator | offline
    info: dict = field(default_factory=dict)

    def adb(self, *args: str, timeout: int = 60) -> subprocess.CompletedProcess:
        if not self.sdk.adb:
            raise DeviceUnavailable("adb indisponível (ANDROID_HOME/SDK incompleto)")
        argv = [str(self.sdk.adb), "-s", self.serial, *args]
        return common.run_cmd(list(argv), timeout=timeout)

    def shell(self, cmd: str, timeout: int = 60) -> str:
        r = self.adb("shell", cmd, timeout=timeout)
        return r.stdout or ""


def detect(sdk: common.SdkLayout, mode_hint: str = "auto") -> Device | None:
    if not sdk.adb:
        return None
    r = common.run_cmd([str(sdk.adb), "devices"], timeout=15)
    serials = []
    for line in (r.stdout or "").splitlines()[1:]:
        parts = line.split()
        if len(parts) >= 2 and parts[1] == "device":
            serials.append(parts[0])
    forced = os.environ.get("ANDROID_SERIAL")
    if forced and forced in serials:
        serials = [forced] + [s for s in serials if s != forced]
    if not serials:
        return None
    serial = serials[0]
    mode = "emulator" if serial.startswith("emulator-") else "physical"
    return Device(serial=serial, sdk=sdk, mode=mode)


# --- ciclo de vida -----------------------------------------------------------

def wait_boot(dev: Device, timeout: int = 180) -> dict:
    deadline = time.time() + timeout
    last = ""
    while time.time() < deadline:
        out = dev.shell("getprop sys.boot_completed").strip()
        if out == "1":
            return {"booted": True, "waited_sec": round(time.time() - (deadline - timeout), 1)}
        last = out
        time.sleep(3)
    return {"booted": False, "last_prop": last, "timeout_sec": timeout}


def force_stop(dev: Device) -> None:
    dev.adb("shell", "am", "force-stop", PKG)
    time.sleep(1.0)


def clear_data(dev: Device) -> None:
    dev.adb("shell", "pm", "clear", PKG)
    time.sleep(0.8)


def launch(dev: Device, action_extra: list[str] | None = None) -> dict:
    args = ["shell", "am", "start", "-W", "-n", ACTIVITY]
    args += (action_extra or [])
    r = dev.adb(*args, timeout=30)
    out = (r.stdout or "") + (r.stderr or "")
    started = "Status: ok" in out or "Status: starting" in out
    return {"started": started, "raw": out.strip()[:2000]}


def pid_of(dev: Device) -> str | None:
    out = dev.shell(f"pidof {PKG}")
    return out.strip().split()[0] if out.strip() else None


# --- capturas forenses -------------------------------------------------------

LOGCAT_BUFFERS = ["main", "system", "crash", "events"]


def capture_logcat(dev: Device, out_dir: Path, tag_filter: bool = True) -> dict:
    files = {}
    # buffer all num format: -b all -d
    r = dev.adb("logcat", "-b", "all", "-d", "-v", "threadtime", timeout=90)
    p = out_dir / "startup_logcat.txt"
    p.write_text((r.stdout or "") + (r.stderr or ""), encoding="utf-8", errors="replace")
    files["startup_logcat.txt"] = str(p)

    crash = dev.adb("logcat", "-b", "crash", "-d", "-v", "threadtime", timeout=30)
    cp = out_dir / "native_crash.txt"
    body = (crash.stdout or "") + (crash.stderr or "")
    cp.write_text(body, encoding="utf-8", errors="replace")
    files["native_crash.txt"] = str(cp)
    return files


def pull_tombstones(dev: Device, out_dir: Path) -> dict:
    tdir = out_dir / "tombstones"
    tdir.mkdir(exist_ok=True)
    info: dict = {"pulled": [], "skipped": None}
    root = dev.adb("root", timeout=15)
    time.sleep(1.0)
    ls = dev.shell("ls -1 /data/tombstones/ 2>/dev/null")
    names = [n.strip() for n in ls.splitlines() if n.strip().startswith("tombstone")]
    if not names:
        info["skipped"] = "sem tombstones (ou sem root no device de release)"
        return info
    for name in names:
        r = dev.adb("pull", f"/data/tombstones/{name}", str(tdir / name), timeout=30)
        if (tdir / name).exists():
            info["pulled"].append(name)
    return info


def device_info(dev: Device, out_dir: Path) -> dict:
    keys = ["ro.product.model", "ro.product.manufacturer", "ro.product.device",
            "ro.build.version.release", "ro.build.version.sdk", "ro.build.version.security_patch",
            "ro.product.cpu.abi", "ro.product.cpu.abilist", "ro.hardware",
            "ro.kernel.qemu", "ro.build.fingerprint"]
    lines = []
    for k in keys:
        lines.append(f"{k}=" + dev.shell(f"getprop {k}").strip())
    lines.append("\n-- wm size / density --")
    lines.append(dev.shell("wm size").strip())
    lines.append(dev.shell("wm density").strip())
    lines.append("\n-- dumpsys package (resumo) --")
    pkg = dev.shell(f"dumpsys package {PKG} | grep -E 'versionName|versionCode|firstInstallTime|lastUpdateTime|granted=true|permission'")
    lines.append(pkg.strip())
    (out_dir / "device_info.txt").write_text("\n".join(lines), encoding="utf-8")
    info = {}
    for line in lines:
        if "=" in line:
            k, _, v = line.partition("=")
            info[k.strip()] = v.strip()
    return info


def gpu_info(dev: Device, out_dir: Path) -> dict:
    lines: list[str] = []
    sf = dev.shell("dumpsys SurfaceFlinger | grep -iE 'GLES|Vulkan|renderer|vendor|GPU'")
    lines.append("-- SurfaceFlinger --\n" + sf.strip())
    vulkan_files = dev.shell("ls -1 /vendor/lib64/vulkan/ /vendor/lib/vulkan/ /system/lib64/vulkan/ /system/lib/vulkan/ 2>/dev/null")
    lines.append("\n-- ICDs Vulkan --\n" + vulkan_files.strip())
    gl = dev.shell("dumpsys SurfaceFlinger | grep -iA2 'GLES:'")
    lines.append("\n-- GLES --\n" + gl.strip())
    # linhas recentes do log com nome do device físico Vulkan
    log = dev.adb("logcat", "-d", "-s", "Vulkan:V", "VYGO:V", "Renderer:V", timeout=20).stdout or ""
    lines.append("\n-- log Vulkan/Renderer --\n" + log.strip())
    (out_dir / "gpu_info.txt").write_text("\n".join(lines), encoding="utf-8")
    return {"icds": [x for x in vulkan_files.splitlines() if x.strip()]}


def loaded_libraries(dev: Device, out_dir: Path) -> dict:
    pid = pid_of(dev)
    info: dict = {"pid": pid, "libraries": []}
    p = out_dir / "loaded_libraries.txt"
    if not pid:
        p.write_text(f"[sem processo {PKG} vivo no momento da captura]\n", encoding="utf-8")
        info["note"] = "processo não vivo"
        return info
    maps = dev.shell(f"cat /proc/{pid}/maps | awk '{{print $6}}' | sort -u")
    interesting = [l for l in maps.splitlines()
                   if re.search(r"vygo|libvulkan|libEGL|libGLES|libandroid|liblog|libc\+\+|libSDL", l)]
    p.write_text("pid=" + pid + "\n\n" + "\n".join(sorted(interesting)) + "\n",
                 encoding="utf-8")
    info["libraries"] = sorted(interesting)
    return info


def screenshot(dev: Device, out_dir: Path, name: str = "first_frame.png") -> dict:
    p = out_dir / name
    r = dev.adb("exec-out", "screencap", "-p", ">", str(p), timeout=30)
    # redirecionamento acima não funciona bem com adb; usar pull via device tmp.
    dev.adb("shell", "screencap", "-p", "/sdcard/vygo_frame.png")
    r2 = dev.adb("pull", "/sdcard/vygo_frame.png", str(p), timeout=30)
    size = p.stat().st_size if p.exists() else 0
    return {"file": str(p), "bytes": size,
            "non_trivial": size > 12_000}


# --- ações de teste (matriz secção 5) ----------------------------------------

def rotate(dev: Device, value: int) -> None:
    dev.shell(f"settings put system user_rotation {value}")
    dev.shell(f"wm rotation {value}")
    time.sleep(1.5)


def go_home(dev: Device) -> None:
    dev.adb("shell", "input", "keyevent", "KEYCODE_HOME")
    time.sleep(1.2)


def resume(dev: Device) -> None:
    launch(dev)
    time.sleep(2.0)


def trim_memory(dev: Device, level: str = "RUNNING_LOW") -> None:
    dev.shell(f"am send-trim-memory {PKG} {level}")
    time.sleep(1.0)


def package_version(dev: Device) -> str:
    return dev.shell(f"dumpsys package {PKG} | grep -m1 versionName").strip()
