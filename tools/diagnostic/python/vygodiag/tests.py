"""Matriz de testes automatizados (secção 5 do 5B.4).

Sem dispositivo, cada teste fica SKIPPED com motivo explícito — nunca PASS
sem execução. Com dispositivo, cada teste regista duração, evidência e
estado: PASS / FAIL / SKIPPED / ERROR / INFO.
"""
from __future__ import annotations

import re
import time
import traceback
from dataclasses import dataclass, field
from pathlib import Path

from . import adb_device as adb
from . import logparse

REPEAT_DEFAULT = 5


@dataclass
class Ctx:
    run_dir: Path
    dev: adb.Device | None
    repeat: int = REPEAT_DEFAULT
    note: str = ""
    results: list[dict] = field(default_factory=list)

    def skip(self, name: str, reason: str, desc: str = ""):
        self.results.append({"name": name, "description": desc,
                              "status": "SKIPPED", "evidence": [],
                              "duration_sec": 0.0, "note": reason})

    def record(self, name: str, desc: str, status: str, evidence: list,
               note: str, start: float):
        self.results.append({"name": name, "description": desc,
                              "status": status, "evidence": evidence,
                              "duration_sec": round(time.time() - start, 2),
                              "note": note})


def _fresh_logcat(dev: adb.Device):
    dev.adb("logcat", "-c", timeout=15)


def _recent_log(dev: adb.Device, seconds: int = 25) -> str:
    r = dev.adb("logcat", "-b", "all", "-d", "-v", "threadtime", timeout=60)
    return r.stdout or ""


def _boot_reached(text: str) -> bool:
    return "VYGO_BOOT_010" in text


def _fatal_present(text: str) -> list[str]:
    bad = []
    for pat, label in [
        (r"UnsatisfiedLinkError|dlopen failed|cannot locate symbol", "load de .so"),
        (r"FATAL EXCEPTION", "exceção fatal Java"),
        (r"SIGSEGV|SIGABRT|signal \d+", "sinal nativo"),
        (r"FALHA CRITICA", "falha crítica VYGO"),
        (r"VRE-032|vkCreateDevice falhou|vkCreateInstance", "falha Vulkan"),
    ]:
        if re.search(pat, text, re.IGNORECASE):
            bad.append(label)
    return bad


# --- testes individuais -----------------------------------------------------

def t_cold_start(ctx: Ctx) -> None:
    name, desc = "cold_start", "Arranque a frio: force-stop, lançar e esperar BOOT_010"
    if not ctx.dev:
        return ctx.skip(name, "sem dispositivo", desc)
    start = time.time(); dev = ctx.dev
    try:
        adb.force_stop(dev); _fresh_logcat(dev)
        r = adb.launch(dev)
        time.sleep(18)
        text = _recent_log(dev)
        bad = _fatal_present(text)
        ok = r["started"] and not bad and _boot_reached(text)
        ctx.record(name, desc, "PASS" if ok else "FAIL",
                   [r["raw"].splitlines()[0] if r["raw"] else "",
                    "BOOT_010=" + ("SIM" if _boot_reached(text) else "NAO")],
                   "fatal: " + ", ".join(bad) if bad else "sem erros fatais",
                   start)
    except Exception as e:
        ctx.record(name, desc, "ERROR", [traceback.format_exc()[-800:]], str(e), start)


def t_warm_start(ctx: Ctx) -> None:
    name, desc = "warm_start", "Segundo arranque com processo vivo (HOME → retomar)"
    if not ctx.dev:
        return ctx.skip(name, "sem dispositivo", desc)
    start = time.time(); dev = ctx.dev
    try:
        adb.go_home(dev); time.sleep(1.0)
        r = adb.launch(dev); time.sleep(8)
        text = _recent_log(dev); bad = _fatal_present(text)
        alive = bool(adb.pid_of(dev))
        ok = r["started"] and alive and not bad
        ctx.record(name, desc, "PASS" if ok else "FAIL",
                   [f"pid={adb.pid_of(dev)}", "started=" + str(r["started"])],
                   "fatal: " + ", ".join(bad) if bad else "processo vivo", start)
    except Exception as e:
        ctx.record(name, desc, "ERROR", [traceback.format_exc()[-800:]], str(e), start)


def t_restart_app(ctx: Ctx) -> None:
    name, desc = "restart_app", "Reinício da app (force-stop → start), sem reiniciar o SO"
    if not ctx.dev:
        return ctx.skip(name, "sem dispositivo", desc)
    start = time.time(); dev = ctx.dev
    try:
        adb.force_stop(dev); time.sleep(1.0); _fresh_logcat(dev)
        r = adb.launch(dev); time.sleep(15)
        text = _recent_log(dev); bad = _fatal_present(text)
        ok = r["started"] and not bad and _boot_reached(text)
        ctx.record(name, desc, "PASS" if ok else "FAIL",
                   ["BOOT_010=" + ("SIM" if _boot_reached(text) else "NAO")],
                   "fatal: " + ", ".join(bad) if bad else "reiniciou sem erros", start)
    except Exception as e:
        ctx.record(name, desc, "ERROR", [traceback.format_exc()[-800:]], str(e), start)


def t_pause_resume(ctx: Ctx) -> None:
    name, desc = "pause_resume", "Pausa (HOME) e retoma da Activity"
    if not ctx.dev:
        return ctx.skip(name, "sem dispositivo", desc)
    start = time.time(); dev = ctx.dev
    try:
        adb.go_home(dev); time.sleep(2.0)
        adb.resume(dev); time.sleep(6)
        alive = bool(adb.pid_of(dev)); bad = _fatal_present(_recent_log(dev))
        ok = alive and not bad
        ctx.record(name, desc, "PASS" if ok else "FAIL",
                   [f"pid vivo={alive}"], "fatal: " + ", ".join(bad) if bad else "ok", start)
    except Exception as e:
        ctx.record(name, desc, "ERROR", [traceback.format_exc()[-800:]], str(e), start)


def t_orientation(ctx: Ctx) -> None:
    name, desc = "orientation_change", "Mudança de orientação 0 → 1 → 0 sem crash"
    if not ctx.dev:
        return ctx.skip(name, "sem dispositivo", desc)
    start = time.time(); dev = ctx.dev
    try:
        for rot in (1, 0):
            adb.rotate(dev, rot); time.sleep(2.5)
        alive = bool(adb.pid_of(dev)); bad = _fatal_present(_recent_log(dev))
        ok = alive and not bad
        ctx.record(name, desc, "PASS" if ok else "FAIL",
                   [f"pid vivo={alive}"], "fatal: " + ", ".join(bad) if bad else "ok", start)
    except Exception as e:
        ctx.record(name, desc, "ERROR", [traceback.format_exc()[-800:]], str(e), start)


def t_focus_loss(ctx: Ctx) -> None:
    name, desc = "focus_loss", "Perda de foco (outra app por instante) e regresso"
    if not ctx.dev:
        return ctx.skip(name, "sem dispositivo", desc)
    start = time.time(); dev = ctx.dev
    try:
        dev.adb("shell", "am", "start", "-a", "android.settings.SETTINGS"); time.sleep(2.5)
        adb.resume(dev); time.sleep(5)
        alive = bool(adb.pid_of(dev)); bad = _fatal_present(_recent_log(dev))
        ctx.record(name, desc, "PASS" if alive and not bad else "FAIL",
                   [f"pid vivo={alive}"],
                   "fatal: " + ", ".join(bad) if bad else "ok", start)
    except Exception as e:
        ctx.record(name, desc, "ERROR", [traceback.format_exc()[-800:]], str(e), start)


def t_low_memory(ctx: Ctx) -> None:
    name, desc = "low_memory_pressure", "onTrimMemory RUNNING_LOW / RUNNING_CRITICAL"
    if not ctx.dev:
        return ctx.skip(name, "sem dispositivo", desc)
    start = time.time(); dev = ctx.dev
    try:
        adb.trim_memory(dev, "RUNNING_LOW"); adb.trim_memory(dev, "RUNNING_CRITICAL")
        time.sleep(3)
        alive = bool(adb.pid_of(dev)); bad = _fatal_present(_recent_log(dev))
        ctx.record(name, desc, "PASS" if alive and not bad else "FAIL",
                   [f"pid vivo={alive}"],
                   "fatal: " + ", ".join(bad) if bad else "sobreviveu à pressão", start)
    except Exception as e:
        ctx.record(name, desc, "ERROR", [traceback.format_exc()[-800:]], str(e), start)


def t_vulkan_init(ctx: Ctx) -> None:
    name, desc = "vulkan_init_evidence", "Evidência de inicialização Vulkan (BOOT_007 / dispositivo)"
    if not ctx.dev:
        return ctx.skip(name, "sem dispositivo", desc)
    start = time.time()
    try:
        text = _recent_log(ctx.dev)
        has_007 = "VYGO_BOOT_007" in text
        vre_errors = re.findall(r"VRE-\d+[^\n]*", text)
        status = "PASS" if has_007 and not vre_errors else ("FAIL" if vre_errors else "INFO")
        ctx.record(name, desc, status,
                   ["BOOT_007=" + str(has_007)] + vre_errors[:5],
                   "sem erros VRE" if not vre_errors else "; ".join(vre_errors[:3]), start)
    except Exception as e:
        ctx.record(name, desc, "ERROR", [traceback.format_exc()[-800:]], str(e), start)


def t_first_run_empty(ctx: Ctx) -> None:
    name, desc = "first_run_no_project", "Primeiro arranque sem dados (pm clear) não deve crashar"
    if not ctx.dev:
        return ctx.skip(name, "sem dispositivo", desc)
    start = time.time(); dev = ctx.dev
    try:
        adb.clear_data(dev); _fresh_logcat(dev)
        r = adb.launch(dev); time.sleep(15)
        text = _recent_log(dev); bad = _fatal_present(text)
        ok = r["started"] and not bad
        ctx.record(name, desc, "PASS" if ok else "FAIL",
                   ["clear data ok", "fatal=" + ",".join(bad)],
                   "folders/SAF: ver linhas 'pasta de ficheiros' no log", start)
    except Exception as e:
        ctx.record(name, desc, "ERROR", [traceback.format_exc()[-800:]], str(e), start)


def t_second_launch_state(ctx: Ctx) -> None:
    name, desc = "second_launch_state", "Segundo arranque: processo e estado preservados"
    if not ctx.dev:
        return ctx.skip(name, "sem dispositivo", desc)
    start = time.time(); dev = ctx.dev
    try:
        adb.launch(dev); time.sleep(10)
        alive = bool(adb.pid_of(dev)); bad = _fatal_present(_recent_log(dev))
        ctx.record(name, desc, "PASS" if alive and not bad else "FAIL",
                   [f"pid={adb.pid_of(dev)}"], "fatal: " + ", ".join(bad) if bad else "ok", start)
    except Exception as e:
        ctx.record(name, desc, "ERROR", [traceback.format_exc()[-800:]], str(e), start)


def t_first_frame(ctx: Ctx) -> None:
    name, desc = "first_frame_present", "Primeiro frame capturável (screenshot não trivial)"
    if not ctx.dev:
        return ctx.skip(name, "sem dispositivo", desc)
    start = time.time(); dev = ctx.dev
    try:
        shot = adb.screenshot(dev, ctx.run_dir)
        ok = shot["non_trivial"]
        ctx.record(name, desc, "PASS" if ok else "INFO",
                   [f"{shot['bytes']} bytes em {shot['file']}"],
                   "screenshot vazio/pequeno pode significar ecrã preto antes do primeiro frame",
                   start)
    except Exception as e:
        ctx.record(name, desc, "ERROR", [traceback.format_exc()[-800:]], str(e), start)


def t_normal_exit(ctx: Ctx) -> None:
    name, desc = "normal_exit", "Encerramento por force-stop sem novo fatal"
    if not ctx.dev:
        return ctx.skip(name, "sem dispositivo", desc)
    start = time.time(); dev = ctx.dev
    try:
        adb.force_stop(dev); time.sleep(2)
        text = _recent_log(dev); bad = [b for b in _fatal_present(text) if b != "falha crítica VYGO"]
        ctx.record(name, desc, "PASS" if not bad else "FAIL",
                   ["processo parado"], "fatal remanescente: " + ", ".join(bad) if bad else "ok",
                   start)
    except Exception as e:
        ctx.record(name, desc, "ERROR", [traceback.format_exc()[-800:]], str(e), start)


def t_repeat_cold_start(ctx: Ctx) -> None:
    name, desc = f"repeat_cold_start_x{ctx.repeat}", f"{ctx.repeat} arranques a frio (falhas intermitentes)"
    if not ctx.dev:
        return ctx.skip(name, "sem dispositivo", desc)
    start = time.time()
    crashes = 0
    for i in range(ctx.repeat):
        adb.force_stop(ctx.dev); _fresh_logcat(ctx.dev)
        adb.launch(ctx.dev); time.sleep(12)
        if _fatal_present(_recent_log(ctx.dev)):
            crashes += 1
    status = "PASS" if crashes == 0 else "FAIL"
    ctx.record(name, desc, status,
               [f"crashes={crashes}/{ctx.repeat}"],
               "intermitente" if 0 < crashes < ctx.repeat else ("estavel" if crashes == 0 else "falha consistente"),
               start)


TESTS = [
    t_first_run_empty, t_cold_start, t_warm_start, t_restart_app,
    t_pause_resume, t_orientation, t_focus_loss, t_low_memory,
    t_vulkan_init, t_second_launch_state, t_first_frame, t_normal_exit,
    t_repeat_cold_start,
]


def run(ctx: Ctx) -> list[dict]:
    for fn in TESTS:
        try:
            fn(ctx)
        except Exception as e:
            ctx.results.append({"name": fn.__name__, "status": "ERROR",
                                 "evidence": [traceback.format_exc()[-800:]],
                                 "note": str(e), "duration_sec": 0.0})
    return ctx.results


def summary(results: list[dict]) -> dict:
    counts: dict[str, int] = {}
    for r in results:
        counts[r["status"]] = counts.get(r["status"], 0) + 1
    return {"total": len(results), "counts": counts,
            "failures": [r for r in results if r["status"] == "FAIL"],
            "errors": [r for r in results if r["status"] == "ERROR"],
            "skipped": [r for r in results if r["status"] == "SKIPPED"]}
