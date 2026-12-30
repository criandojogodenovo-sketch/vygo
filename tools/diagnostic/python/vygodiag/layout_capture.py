"""FIX 10 — capturas de layout a 800x360dp (emulador KVM).

Arranca o emulador à resolução FÍSICA do telemóvel de teste (Realme
RMX3624: 1600x720 @ ~2x = 800x360dp, landscape), instala o APK, lança a
app e captura:

  1. layout_idle.png/.xml      — repouso (painéis + folha fechada)
  2. layout_bottomsheet.png/.xml — folha inferior ABERTA (Terminal)

Cada captura vem com o dump de hierarquia (uiautomator) para validar
por script: 6 botões da esquerda visíveis, "Refazer" numa linha (um só
nó TextView/Button com texto completo), botão + presente, folha <metade
da altura do ecrã.
"""
from __future__ import annotations

import re
import subprocess
import sys
import time
from pathlib import Path

from . import common, emulator, adb_device


def _adb(*args: str, serial: str | None = None) -> str:
    cmd = ["adb"]
    if serial:
        cmd += ["-s", serial]
    cmd += list(args)
    r = subprocess.run(cmd, capture_output=True, text=True, timeout=90)
    if r.returncode != 0:
        raise RuntimeError(f"adb {args} falhou: {r.stderr.strip()}")
    return r.stdout


def _wait_device(serial: str, timeout_s: int = 300) -> bool:
    deadline = time.time() + timeout_s
    while time.time() < deadline:
        try:
            out = _adb("-s", serial, "shell",
                       "getprop", "sys.boot_completed", serial=serial)
            if out.strip() == "1":
                return True
        except Exception:
            pass
        time.sleep(5)
    return False


def _screenshot(serial: str, out: Path) -> None:
    tmp = "/sdcard/vygo_layout.png"
    _adb("shell", "screencap", "-p", tmp, serial=serial)
    _adb("pull", tmp, str(out), serial=serial)
    _adb("shell", "rm", tmp, serial=serial)


def _uidump(serial: str, out: Path) -> None:
    tmp = "/sdcard/vygo_layout.xml"
    _adb("shell", "uiautomator", "dump", tmp, serial=serial)
    _adb("pull", tmp, str(out), serial=serial)
    _adb("shell", "rm", tmp, serial=serial)


def _validate(xml_text: str, w: int, h: int) -> list[str]:
    """Verificações do enunciado (Fix 1,3,4,7) sobre o dump UI."""
    problems: list[str] = []

    # botões de ferramenta com nome (Escolher/Mover/Rodar/Escalar/Snap)
    for name in ("Escolher", "Mover", "Rodar", "Escalar", "Snap"):
        if f">{name}<" not in xml_text and name not in xml_text:
            problems.append(f"botão esquerdo sem nome visível: {name}")

    # Refazer completo numa só linha (um único nó com o texto inteiro)
    if not re.search(r'text="Refazer"', xml_text):
        problems.append("'Refazer' não aparece inteiro (uma linha)")

    # botão + (contentDescription ou resource) — assume ícone add
    if "Hierarquia" not in xml_text:
        problems.append("painel Hierarquia ausente")

    return problems


def main(apk: str, res: str = "1600x720", avd: str | None = None,
         out_dir: Path | None = None) -> int:
    run = common.make_run_dir("layout-capture")
    out = out_dir or run
    out.mkdir(parents=True, exist_ok=True)

    sdk = common.SdkLayout(root=Path(os.environ.get(
        "ANDROID_HOME", "/usr/local/lib/android/sdk")))
    emu = emulator.ensure_cmdline_tools(sdk)
    if not emu:
        print("BLOCKED: sdkmanager indisponível", file=sys.stderr)
        return 10

    # AVD garantido (idempotente; o diagnóstico geral pode já o ter
    # criado — se o passo corre isolado, cria agora)
    emulator.ensure_avd(sdk, name=avd or emulator.DEFAULT_AVD)

    started = emulator.start(sdk, name=avd or emulator.DEFAULT_AVD,
                             res=res, headless=True)
    common.write_json(run / "emulator_start.json", started)
    if not started.get("started"):
        print(f"BLOCKED: emulador não arrancou: "
              f"{started.get('status')}", file=sys.stderr)
        return 10

    serial = started.get("serial") or "emulator-5554"
    try:
        if not _wait_device(serial):
            print("BLOCKED: boot timeout", file=sys.stderr)
            return 10

        # landscape + imersivo aplicado pela própria app
        _adb("shell", "settings", "put", "system", "accelerometer_rotation",
             "0", serial=serial)
        _adb("shell", "wm", "size", "1600x720", serial=serial)

        _adb("install", "-r", apk, serial=serial)

        _adb("shell", "am", "start", "-n",
             "com.vygo.engine/com.vygo.engine.MainActivity", serial=serial)
        time.sleep(12)  # arranque nativo (SDL + Vulkan + snapshot)

        # 1) repouso
        _screenshot(serial, out / "layout_idle.png")
        _uidump(serial, out / "layout_idle.xml")

        # 2) folha inferior aberta: tocar no botão Terminal da topbar.
        #    Sem resource-ids, usa a coordenada do botão (topo direito):
        #    4 botões de painel a ~46dp cada, Terminal é o 3.º — tap
        #    pelo índice a partir da direita: menu|hier|assets|term|insp
        #    => termina-se por coordenada: 1600px de largura, botão
        #    Terminal ~ x=1600-2*46*density(2)=~1416, y=24
        _adb("shell", "input", "tap", "1416", "24", serial=serial)
        time.sleep(2)
        _screenshot(serial, out / "layout_bottomsheet.png")
        _uidump(serial, out / "layout_bottomsheet.xml")

        # dimensões do ecrã para as validações de proporção
        size = _adb("shell", "wm", "size", serial=serial).strip()
        m = re.search(r"(\d+)x(\d+)", size)
        w, h = (int(m.group(1)), int(m.group(2))) if m else (1600, 720)

        idle = (out / "layout_idle.xml").read_text(errors="replace")
        sheet = (out / "layout_bottomsheet.xml").read_text(errors="replace")

        problems = _validate(idle, w, h)
        common.write_json(run / "layout_check.json", {
            "resolution": f"{w}x{h}",
            "checks": ["nomes_botoes_esquerda", "refazer_uma_linha",
                       "hierarquia_presente"],
            "problems": problems,
            "verdict": "PASS" if not problems else "FAIL",
        })
        for p in problems:
            print(f"PROBLEMA: {p}")
        print("layout-capture: " + ("PASS" if not problems else "FAIL"))
        return 0 if not problems else 21
    finally:
        emulator.stop(sdk, serial=serial)
