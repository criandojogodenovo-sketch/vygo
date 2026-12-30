"""Provisioning e ciclo de vida do Android Emulator oficial (secção 2).

Política honesta (regra 9):
- sem /dev/kvm, NÃO se tenta arrancar x86_64 em TCG lento/instável;
  devolvemos BLOCKED e o relatório diz explicitamente "emulador não executado".
- ABI ARM64 não é emulável neste host x86_64 sem aceleração; a instalação
  do APK cobre arm64-v8a em dispositivo físico (caminho ADB documentado).
- Modo GPU: swiftshader_indirect (Vulkan software) quando o host não expõe
  GPU; nunca se troca o backend Vulkan do motor.
"""
from __future__ import annotations

import os
import platform
import subprocess
import time
import urllib.request
import zipfile
from pathlib import Path

from . import common
from . import adb_device

CMDLINE_TOOLS_URL = (
    "https://dl.google.com/android/repository/"
    "commandlinetools-linux-11076708_latest.zip"
)
DEFAULT_API = "34"
DEFAULT_ABI = "x86_64"
DEFAULT_AVD = "vygo_diag_api34_x86_64"


def kvm_ready() -> dict:
    k = Path("/dev/kvm")
    return {
        "exists": k.exists(),
        "readable": os.access(k, os.R_OK) if k.exists() else False,
        "writable": os.access(k, os.W_OK) if k.exists() else False,
        "verdict": "READY" if k.exists() and os.access(k, os.R_OK | os.W_OK) else "BLOCKED",
    }


def ensure_cmdline_tools(root: Path) -> common.SdkLayout:
    root.mkdir(parents=True, exist_ok=True)
    lay = common.detect_sdk()
    if lay.sdkmanager:
        return lay
    common.info("Descarregando cmdline-tools para " + str(root))
    zip_path = root / "cmdline-tools.zip"
    urllib.request.urlretrieve(CMDLINE_TOOLS_URL, zip_path)
    with zipfile.ZipFile(zip_path) as z:
        z.extractall(root / "tmp-tools")
    # Estrutura esperada: cmdline-tools/latest/bin/sdkmanager
    latest = root / "cmdline-tools" / "latest"
    latest.mkdir(parents=True, exist_ok=True)
    extracted = root / "tmp-tools" / "cmdline-tools"
    for item in extracted.iterdir():
        target = latest / item.name
        if target.exists():
            if target.is_dir():
                import shutil as _sh
                _sh.rmtree(target)
            else:
                target.unlink()
        item.rename(target)
    zip_path.unlink(missing_ok=True)
    return common.detect_sdk()


def install_packages(sdk: common.SdkLayout, api: str = DEFAULT_API,
                     abi: str = DEFAULT_ABI) -> dict:
    if not sdk.sdkmanager:
        return {"ok": False, "reason": "sdkmanager ausente"}
    packages = [
        "platform-tools",
        f"platforms;android-{api}",
        "build-tools;34.0.0",
        f"system-images;android-{api};default;{abi}",
        "emulator",
    ]
    lic = subprocess.run("yes | " + str(sdk.sdkmanager) + " --licenses",
                         shell=True, text=True, capture_output=True, timeout=300)
    r = common.run_cmd([str(sdk.sdkmanager), *packages], timeout=900)
    ok = r.returncode == 0
    if not ok:
        common.warn("sdkmanager não retornou 0: " + (r.stderr or "")[-800:])
    return {"ok": ok, "returncode": r.returncode,
            "tail": (r.stdout or "" + r.stderr or "")[-1500:]}


def list_avds(sdk: common.SdkLayout) -> list[str]:
    if not sdk.avdmanager:
        return []
    r = common.run_cmd([str(sdk.avdmanager), "list", "avds"], timeout=30)
    avds = []
    for line in (r.stdout or "").splitlines():
        if line.strip().startswith("Name:"):
            avds.append(line.split(":", 1)[1].strip())
    return avds


def ensure_avd(sdk: common.SdkLayout, name: str = DEFAULT_AVD,
               api: str = DEFAULT_API, abi: str = DEFAULT_ABI) -> dict:
    if name in list_avds(sdk):
        return {"created": False, "name": name}
    if not sdk.avdmanager:
        return {"created": False, "reason": "avdmanager ausente"}
    cmd = [str(sdk.avdmanager), "create", "avd", "-n", name,
           "-k", f"system-images;android-{api};default;{abi}",
           "-d", "pixel_6", "--force"]
    r = common.run_cmd(cmd + ["--silent"], timeout=180)
    return {"created": r.returncode == 0, "name": name,
            "stderr_tail": (r.stderr or "")[-800:]}


def start(sdk: common.SdkLayout, name: str = DEFAULT_AVD,
          gpu: str = "swiftshader_indirect", ram: int = 2048,
          disk_mb: int = 4096, res: str | None = None,
          headless: bool = True) -> dict:
    kvm = kvm_ready()
    if kvm["verdict"] != "READY":
        return {"started": False, "status": "BLOCKED_NO_KVM",
                "reason": kvm,
                "guidance": ("Use um runner CI com /dev/kvm (GitHub ubuntu-latest "
                             "habitualmente expõe), ou execute num dispositivo "
                             "físico via ADB (modo physical).")}
    if not sdk.emulator:
        return {"started": False, "status": "BLOCKED_NO_SDK",
                "reason": "binário emulator ausente"}
    args = [str(sdk.emulator), "-avd", name,
            "-no-boot-anim", "-gpu", gpu,
            "-memory", str(ram), "-partition-size", str(disk_mb)]
    if headless:
        args.append("-no-window")
    if res:
        args += ["-size", res]
    env = os.environ.copy()
    env.setdefault("ANDROID_HOME", str(sdk.root))
    reports_dir = common.DIAG_ROOT / "reports"
    reports_dir.mkdir(parents=True, exist_ok=True)
    logfile = reports_dir / "emulator.log"
    fh = open(logfile, "ab")
    proc = subprocess.Popen(args, stdout=fh, stderr=subprocess.STDOUT, env=env)
    time.sleep(8)
    # Aguardar dispositivo
    dev = adb_device.detect(sdk, "emulator")
    if not dev:
        return {"started": False, "status": "NO_DEVICE_AFTER_START",
                "pid": proc.pid, "log": str(logfile)}
    boot = adb_device.wait_boot(dev, timeout=240)
    return {"started": boot["booted"], "status": "READY" if boot["booted"] else "BOOT_TIMEOUT",
            "pid": proc.pid, "serial": dev.serial, "boot": boot, "log": str(logfile)}


def stop(sdk: common.SdkLayout, serial: str | None = None) -> dict:
    if serial:
        r = common.run_cmd([str(sdk.adb), "-s", serial, "emu", "kill"], timeout=30)
        return {"stopped": r.returncode == 0, "serial": serial}
    r = common.run_cmd([str(sdk.emulator), "-list-avds"], timeout=20)
    return {"stopped": True, "note": "use 'adb emu kill' no dispositivo alvo",
            "avds": (r.stdout or "").split()}
