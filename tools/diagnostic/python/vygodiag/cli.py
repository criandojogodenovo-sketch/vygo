"""Interface de linha de comando `vygo-android-diagnostic`.

Comandos:
  doctor            inventário do ambiente (KVM/RAM/disco/SDK/APK)
  emulator-start    provisão SDK+AVD e boot (sem KVM → BLOCKED explícito)
  emulator-stop     para o emulador/device selecionado
  install           instalar APK (--apk PATH)
  launch            lançar MainActivity
  capture           logcat/crash/tombstones/device/gpu/maps/screenshot
  analyze           gate estático do APK + parse de logcat/checkpoints
  test              matriz da secção 5 (pula com motivo sem dispositivo)
  report            gerar forensic_report.md da run mais recente
  layout-capture    FIX 10: capturas de layout 800x360dp (KVM)
  all               sequência completa: doctor → (emulator|physical|offline)
                    → install → launch → capture → test → analyze → report
"""
from __future__ import annotations

import argparse
import os
import sys
import time
from pathlib import Path

from . import common, inventory, apkgate, emulator, adb_device, logparse
from . import checkpoints as cpmod
from . import tests as testsmod
from . import report as reportmod
from . import layout_capture as layoutmod


def _latest_run() -> Path | None:
    root = common.DIAG_ROOT / "reports"
    if not root.exists():
        return None
    dirs = sorted(p for p in root.iterdir() if p.is_dir())
    return dirs[-1] if dirs else None


def cmd_doctor(_a) -> int:
    return inventory.main()


def cmd_emulator_start(a) -> int:
    sdk = common.detect_sdk()
    lim: list[str] = []
    if not sdk.sdkmanager:
        sdk = emulator.ensure_cmdline_tools(
            Path(os.environ.get("ANDROID_HOME", str(Path.home() / ".vygo/android-sdk"))))
    pkgs = emulator.install_packages(sdk, api=a.api, abi=a.abi)
    if not pkgs["ok"]:
        common.warn("Instalação de pacotes parcial: " + pkgs.get("tail", "")[-400:])
    avd = emulator.ensure_avd(sdk, name=a.avd_name, api=a.api, abi=a.abi)
    common.info(f"AVD: {avd}")
    res = emulator.start(sdk, name=a.avd_name, gpu=a.gpu, ram=a.ram,
                         disk_mb=a.disk, res=a.resolution)
    common.write_json(common.make_run_dir("emulator-start") / "emulator_start.json", res)
    if not res["started"]:
        common.warn("Emulador NÃO arrancou: " + res.get("status", "") +
                    " — " + res.get("reason", "").__str__()[:500])
        print(res)
        return 10  # código reservado: bloqueio de infraestrutura (não teste)
    common.ok(f"Emulador pronto em {res['serial']}")
    print(res)
    return 0


def cmd_emulator_stop(_a) -> int:
    sdk = common.detect_sdk()
    print(emulator.stop(sdk))
    return 0


def cmd_layout_capture(a) -> int:
    """FIX 10: capturas de layout 800x360dp (1600x720 @2x, emulador KVM)."""
    return layoutmod.main(apk=a.apk, res=a.resolution,
                          avd=a.avd_name)


def _pick_apk(explicit: str | None) -> Path | None:
    if explicit:
        p = Path(explicit)
        return p if p.exists() else None
    for cand in inventory.collect()["apk_candidates"]:
        return Path(cand)
    return None


def cmd_install(a) -> int:
    sdk = common.detect_sdk()
    dev = adb_device.detect(sdk)
    if not dev:
        common.err("Nenhum dispositivo ADB. Use modo físico com telemóvel ligado, "
                   "ou emulator-start primeiro.")
        return 11
    apk = _pick_apk(a.apk)
    if not apk:
        common.err("APK não encontrado (--apk PATH).")
        return 12
    r = dev.adb("install", "-r", "-d", str(apk), timeout=180)
    print(r.stdout); print(r.stderr, file=sys.stderr)
    return 0 if r.returncode == 0 else 13


def cmd_launch(a) -> int:
    dev = adb_device.detect(common.detect_sdk())
    if not dev:
        common.err("Sem dispositivo ADB."); return 11
    res = adb_device.launch(dev)
    print(res)
    if a.wait:
        time.sleep(a.wait)
    return 0 if res["started"] else 14


def cmd_capture(a) -> int:
    run_dir = Path(a.run_dir) if a.run_dir else (_latest_run() or common.make_run_dir("capture"))
    run_dir.mkdir(parents=True, exist_ok=True)
    dev = adb_device.detect(common.detect_sdk())
    if not dev:
        reportmod.ensure_placeholders(run_dir, [
            "startup_logcat.txt", "native_crash.txt", "device_info.txt",
            "gpu_info.txt", "loaded_libraries.txt"])
        common.warn("Sem dispositivo: placeholders escritos (sem dados inventados).")
        return 11
    adb_device.capture_logcat(dev, run_dir)
    adb_device.pull_tombstones(dev, run_dir)
    di = adb_device.device_info(dev, run_dir)
    gi = adb_device.gpu_info(dev, run_dir)
    li = adb_device.loaded_libraries(dev, run_dir)
    common.write_json(run_dir / "capture_meta.json",
                      {"device": di, "gpu": gi, "libs": li, "ts": common.utc_stamp()})
    common.ok(f"Captura em {run_dir}")
    return 0


def _parse_run_logs(run_dir: Path) -> list[dict]:
    text = ""
    for name in ("startup_logcat.txt", "native_crash.txt"):
        p = run_dir / name
        if p.exists():
            text += p.read_text(encoding="utf-8", errors="ignore") + "\n"
    return logparse.parse_text(text)


def cmd_analyze(a) -> int:
    run_dir = Path(a.run_dir) if a.run_dir else common.make_run_dir("analyze")
    run_dir.mkdir(parents=True, exist_ok=True)
    gate = None
    evidence: dict = {}
    apk = _pick_apk(a.apk)
    if apk:
        gate = apkgate.analyze(apk)
        evidence.update(gate["evidence"])
        common.write_json(run_dir / "apk_gate.json", gate)
        common.info(apkgate.render(gate))
    records = _parse_run_logs(run_dir)
    available = {"runtime": (run_dir / "startup_logcat.txt").exists()}
    cps = cpmod.evaluate("\n".join(r.raw for r in records), evidence, available)
    common.write_json(run_dir / "checkpoints.json", cps)
    errs = logparse.summarize(records)
    common.write_json(run_dir / "errors.json", errs)
    events = reportmod.build_timeline([r.__dict__ for r in records])
    reportmod.write_timeline(events, run_dir / "initialization_timeline.txt")
    verdict = reportmod.verdict(cps, errs, "offline" if not available["runtime"] else "runtime",
                                available["runtime"])
    common.write_json(run_dir / "verdict.json", verdict)
    common.ok(f"Veredito: {verdict['verdict']}")
    return 0 if verdict["verdict"] not in ("GATE_FAIL",) else 20


def cmd_test(a) -> int:
    run_dir = Path(a.run_dir) if a.run_dir else (_latest_run() or common.make_run_dir("test"))
    run_dir.mkdir(parents=True, exist_ok=True)
    sdk = common.detect_sdk()
    dev = adb_device.detect(sdk)
    ctx = testsmod.Ctx(run_dir=run_dir, dev=dev, repeat=a.repeat)
    results = testsmod.run(ctx)
    summary = testsmod.summary(results)
    common.write_json(run_dir / "test_results.json",
                      {"summary": summary, "results": results})
    print(common.json.dumps(summary, indent=2, ensure_ascii=False))
    return 0 if not summary["failures"] and not summary["errors"] else 21


def cmd_report(a) -> int:
    run_dir = Path(a.run_dir) if a.run_dir else (_latest_run() or common.make_run_dir("report"))
    run_dir.mkdir(parents=True, exist_ok=True)
    # Reaproveita artefactos da run
    gate = common.read_json(run_dir / "apk_gate.json") if (run_dir / "apk_gate.json").exists() else None
    cps = common.read_json(run_dir / "checkpoints.json") if (run_dir / "checkpoints.json").exists() else []
    testj = common.read_json(run_dir / "test_results.json") if (run_dir / "test_results.json").exists() else {}
    records = [dict(**r) for r in []]
    if (run_dir / "startup_logcat.txt").exists():
        records = [r.__dict__ for r in logparse.parse_text(
            (run_dir / "startup_logcat.txt").read_text(encoding="utf-8", errors="ignore"))]
    errs = logparse.summarize(records)
    events = reportmod.build_timeline(records)
    reportmod.write_timeline(events, run_dir / "initialization_timeline.txt")
    verdict = reportmod.verdict(cps, errs, a.mode, bool(testj.get("summary", {}).get("total")))
    meta = {"run_id": run_dir.name, "mode": a.mode, "generated_at": common.utc_stamp(),
            "repo_commit": os.environ.get("VYGO_COMMIT", ""),
            "apk": gate["apk"] if gate else None}
    limitations: list[str] = []
    if not cps or all(c["status"] in ("SKIPPED", "INFO", "MISSING") for c in cps if c["group"] != "build"):
        limitations.append("Sem evidência de runtime: emulador/dispositivo não executado nesta run.")
    if gate and gate["verdict"] != "GATE_PASS":
        limitations.append("Gate estático do APK não passou — ver apk_gate.json.")
    envdoc = common.read_json(run_dir / "doctor.json") if (run_dir / "doctor.json").exists() else None
    capture_meta = common.read_json(run_dir / "capture_meta.json") if (run_dir / "capture_meta.json").exists() else {}
    reportmod.write_forensic_md(
        run_dir / "forensic_report.md", meta=meta, verdict=verdict,
        checkpoints=cps, events=events, errors=errs, tests=testj, gate=gate,
        device=capture_meta.get("device", {}), gpu=capture_meta.get("gpu", {}),
        libs=capture_meta.get("libs", {}), limitations=limitations, env_doctor=envdoc)
    reportmod.ensure_placeholders(run_dir, [
        "startup_logcat.txt", "native_crash.txt", "device_info.txt",
        "gpu_info.txt", "loaded_libraries.txt"])
    common.ok(f"Relatório: {run_dir / 'forensic_report.md'}")
    print("Veredito:", verdict["verdict"])
    return 0


def cmd_all(a) -> int:
    mode = a.mode
    run_dir = common.make_run_dir(mode)
    common.info(f"Run {run_dir.name} (modo {mode})")
    # 1. inventário
    inv = inventory.collect()
    common.write_json(run_dir / "doctor.json", inv)

    # 2. gate APK offline (sempre, se houver APK)
    gate = None; evidence = {}
    apk = _pick_apk(a.apk)
    if apk:
        gate = apkgate.analyze(apk); evidence.update(gate["evidence"])
        common.write_json(run_dir / "apk_gate.json", gate)

    # 3. ambiente runtime
    dev = None; limitations: list[str] = []
    sdk = common.detect_sdk()
    if mode == "emulator":
        kvm_ok = emulator.kvm_ready()["verdict"] == "READY"
        if not kvm_ok:
            limitations.append("KVM indisponível neste hospedeiro: emulador não iniciado (BLOCKED_NO_KVM).")
            mode = "static-fallback"
        else:
            sdk = emulator.ensure_cmdline_tools(
                Path(os.environ.get("ANDROID_HOME", str(Path.home() / ".vygo/android-sdk"))))
            emulator.install_packages(sdk)
            emulator.ensure_avd(sdk)
            st = emulator.start(sdk)
            if not st["started"]:
                limitations.append("Emulador falhou ao arrancar: " + st.get("status", ""))
            else:
                dev = adb_device.detect(sdk)
    elif mode == "physical":
        dev = adb_device.detect(sdk)
        if not dev:
            limitations.append("Nenhum dispositivo físico em ADB (ative depuração USB).")
    else:
        limitations.append("Modo offline: só gate estático do APK; sem runtime.")
        kvm = emulator.kvm_ready()
        if kvm["verdict"] != "READY":
            limitations.append(
                "Emulador não iniciado: /dev/kvm indisponível (BLOCKED_NO_KVM); "
                "usar runner com KVM ou telemóvel físico em ADB (--mode physical).")

    # 4. instalar + arrancar (se device)
    if dev and apk:
        r = dev.adb("install", "-r", "-d", str(apk), timeout=180)
        common.write_json(run_dir / "install.json",
                          {"returncode": r.returncode, "stdout": r.stdout[-2000:],
                           "stderr": r.stderr[-2000:]})
        adb_device.launch(dev)
        time.sleep(a.wait)

    # 5. captura
    if dev:
        adb_device.capture_logcat(dev, run_dir)
        adb_device.pull_tombstones(dev, run_dir)
        di = adb_device.device_info(dev, run_dir)
        gi = adb_device.gpu_info(dev, run_dir)
        li = adb_device.loaded_libraries(dev, run_dir)
        shot = adb_device.screenshot(dev, run_dir)
        common.write_json(run_dir / "capture_meta.json",
                          {"device": di, "gpu": gi, "libs": li,
                           "screenshot": shot})
    else:
        reportmod.ensure_placeholders(run_dir, [
            "startup_logcat.txt", "native_crash.txt", "device_info.txt",
            "gpu_info.txt", "loaded_libraries.txt"])

    # 6. testes
    ctx = testsmod.Ctx(run_dir=run_dir, dev=dev, repeat=a.repeat)
    results = testsmod.run(ctx)
    summary = testsmod.summary(results)
    common.write_json(run_dir / "test_results.json", {"summary": summary, "results": results})

    # 7. análise + relatório
    records = []
    if (run_dir / "startup_logcat.txt").exists():
        records = [r.__dict__ for r in logparse.parse_text(
            (run_dir / "startup_logcat.txt").read_text(encoding="utf-8", errors="ignore"))]
    available = {"runtime": dev is not None}
    cps = cpmod.evaluate("\n".join(r.get("raw", "") for r in records), evidence, available)
    common.write_json(run_dir / "checkpoints.json", cps)
    errs = logparse.summarize(records)
    common.write_json(run_dir / "errors.json", errs)
    events = reportmod.build_timeline(records)
    reportmod.write_timeline(events, run_dir / "initialization_timeline.txt")
    verdict = reportmod.verdict(cps, errs, mode, dev is not None)
    common.write_json(run_dir / "verdict.json", verdict)

    meta = {"run_id": run_dir.name, "mode": mode, "generated_at": common.utc_stamp(),
            "repo_commit": os.environ.get("VYGO_COMMIT", ""), "apk": str(apk) if apk else None}
    reportmod.write_forensic_md(
        run_dir / "forensic_report.md", meta=meta, verdict=verdict, checkpoints=cps,
        events=events, errors=errs, tests={"summary": summary, "results": results},
        gate=gate,
        device=(common.read_json(run_dir / "capture_meta.json").get("device", {})
                if (run_dir / "capture_meta.json").exists() else {}),
        gpu=(common.read_json(run_dir / "capture_meta.json").get("gpu", {})
             if (run_dir / "capture_meta.json").exists() else {}),
        libs=(common.read_json(run_dir / "capture_meta.json").get("libs", {})
              if (run_dir / "capture_meta.json").exists() else {}),
        limitations=limitations, env_doctor=inv)

    print("\n== RESUMO ==")
    print("run:", run_dir)
    print("verdict:", verdict["verdict"])
    print("tests:", summary)
    for lim in limitations:
        common.warn(lim)
    # código strict: falhas reais em device → não-zero; bloqueio infra → 10
    if dev and (summary["failures"] or summary["errors"]):
        return 21
    if not dev and limitations:
        return 10
    return 0


def build_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(prog="vygo-android-diagnostic",
                                description="Diagnóstico forense do arranque Android da VYGO (5B.4)")
    sub = p.add_subparsers(dest="cmd", required=True)

    sub.add_parser("doctor")

    e = sub.add_parser("emulator-start", help="provissionar e arrancar emulador")
    e.add_argument("--api", default="34"); e.add_argument("--abi", default="x86_64")
    e.add_argument("--avd-name", default="vygo_diag_api34_x86_64")
    e.add_argument("--gpu", default="swiftshader_indirect")
    e.add_argument("--ram", type=int, default=2048)
    e.add_argument("--disk", type=int, default=4096)
    e.add_argument("--resolution", default=None)

    sub.add_parser("emulator-stop")

    i = sub.add_parser("install"); i.add_argument("--apk", default=None)
    l = sub.add_parser("launch"); l.add_argument("--wait", type=int, default=0)
    c = sub.add_parser("capture"); c.add_argument("--run-dir", default=None)
    an = sub.add_parser("analyze"); an.add_argument("--apk", default=None)
    an.add_argument("--run-dir", default=None)
    t = sub.add_parser("test"); t.add_argument("--repeat", type=int, default=testsmod.REPEAT_DEFAULT)
    t.add_argument("--run-dir", default=None)
    r = sub.add_parser("report"); r.add_argument("--run-dir", default=None)
    r.add_argument("--mode", default="offline")

    lc = sub.add_parser("layout-capture",
                        help="FIX 10: capturas 800x360dp (emulador KVM)")
    lc.add_argument("--apk", default=None)
    lc.add_argument("--resolution", default="1600x720")
    lc.add_argument("--avd-name", default="vygo_diag_api34_x86_64")

    al = sub.add_parser("all")
    al.add_argument("--mode", choices=["emulator", "physical", "offline"], default="offline")
    al.add_argument("--apk", default=None)
    al.add_argument("--repeat", type=int, default=testsmod.REPEAT_DEFAULT)
    al.add_argument("--wait", type=int, default=15)
    return p


def main(argv: list[str] | None = None) -> int:
    args = build_parser().parse_args(argv)
    handlers = {
        "doctor": cmd_doctor,
        "emulator-start": cmd_emulator_start,
        "emulator-stop": cmd_emulator_stop,
        "install": cmd_install,
        "launch": cmd_launch,
        "capture": cmd_capture,
        "analyze": cmd_analyze,
        "test": cmd_test,
        "report": cmd_report,
        "all": cmd_all,
        "layout-capture": cmd_layout_capture,
    }
    return handlers[args.cmd](args)


if __name__ == "__main__":
    raise SystemExit(main())
