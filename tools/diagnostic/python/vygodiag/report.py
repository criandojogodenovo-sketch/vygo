"""Gerador de relatório forense por execução (secção 6 do 5B.4).

Ficheiros exigidos no diretório da run:
  startup_logcat.txt · native_crash.txt · tombstones/ · device_info.txt ·
  gpu_info.txt · loaded_libraries.txt · initialization_timeline.txt ·
  test_results.json · forensic_report.md
"""
from __future__ import annotations

import datetime as _dt
import json
import shutil
from pathlib import Path

from . import checkpoints as cpmod
from . import logparse


# --- timeline ----------------------------------------------------------------

_MARKER = __import__("re").compile(r"VYGO_BOOT_(\d+)\b(.*)")


def parse_ts(ts: str | None) -> _dt.datetime | None:
    if not ts:
        return None
    try:
        return _dt.datetime.strptime(ts, "%m-%d %H:%M:%S.%f").replace(
            year=_dt.datetime.now().year)
    except ValueError:
        return None


def build_timeline(records: list[dict]) -> list[dict]:
    """Ordena eventos: marcadores BOOT + erros categorizados."""
    events: list[dict] = []
    for r in records:
        m = _MARKER.search(r.get("msg", ""))
        if m:
            events.append({"ts": r["ts"], "kind": f"BOOT_{m.group(1)}",
                           "text": r["msg"].strip(), "level": r.get("level")})
        for cat in r.get("categories", []):
            if cat in ("unsatisfied_link", "fatal_exception", "native_signal",
                       "vulkan_error", "sdl_error", "jni_error", "anr",
                       "permission", "memory", "tombstone"):
                events.append({"ts": r["ts"], "kind": cat,
                               "tag": r.get("tag"), "text": r["msg"].strip()[:300],
                               "level": r.get("level")})
    events.sort(key=lambda e: (parse_ts(e.get("ts")) or _dt.datetime.min,
                               e.get("kind", "")))
    # deltas entre marcadores BOOT consecutivos
    prev = None
    for e in events:
        if e["kind"].startswith("BOOT_"):
            cur = parse_ts(e["ts"])
            if prev and cur:
                e["delta_ms_from_previous_boot"] = int((cur - prev).total_seconds() * 1000)
            if cur:
                prev = cur
    return events


def write_timeline(events: list[dict], path: Path) -> None:
    lines = ["# Timeline de inicialização VYGO", ""]
    lines.append(f"{'timestamp':<22} {'evento':<22} {'Δms':>8}  detalhe")
    for e in events:
        delta = e.get("delta_ms_from_previous_boot", "")
        text = e["text"].replace("\n", " ")[:140]
        lines.append(f"{(e.get('ts') or '-'):<22} {e['kind']:<22} {str(delta):>8}  {text}")
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")


# --- veredito ----------------------------------------------------------------

def verdict(checkpoints: list[dict], errors: dict, mode: str,
            device_present: bool) -> dict:
    fail = [c for c in checkpoints if c["status"] == "FAIL"]
    if not device_present:
        v = "STATIC_ONLY"
    elif any("unsatisfied_link" in k for k in errors):
        v = "LOAD_FAILED_NATIVE_LIB"
    elif any(c["cp_id"] in ("cp-lib-vygo-loaded", "cp-sdl-bootstrap") and c["status"] == "FAIL"
             for c in fail):
        v = "LOAD_FAILED_NATIVE_LIB"
    elif fail:
        v = "CRASHED_AT_" + fail[0]["cp_id"]
    elif any(c["cp_id"] == "cp-main-loop" and c["status"] == "PASS" for c in checkpoints):
        v = "BOOT_OK"
    else:
        v = "NO_RUNTIME_EVIDENCE"

    last = cpmod.last_passed(checkpoints)
    first = cpmod.first_failure(checkpoints)
    # primeiro erro por ordem de categoria/prioridade já vem de logparse
    return {"verdict": v,
            "last_passed_checkpoint": last,
            "first_failed_checkpoint": first,
            "runtime_device": device_present}


# --- relatório markdown ------------------------------------------------------

def _table_checkpoints(checkpoints: list[dict]) -> list[str]:
    lines = ["| Checkpoint | Estado | Evidência / fatal | Subsistema |",
             "|---|---|---|---|"]
    for c in checkpoints:
        ev = "; ".join(c["evidence"][:2]) or c["note"] or "—"
        ev = ev.replace("|", "/").replace("\n", " ")[:160]
        fatal = "; ".join(c["fatal"][:2])
        cell = ev + (f" ⛔ {fatal.replace('|','/')[:160]}" if fatal else "")
        lines.append(f"| `{c['cp_id']}` {c['title']} | {c['status']} | {cell} | "
                     f"{c.get('fatal_subsystem') or c['group']} |")
    return lines


def write_forensic_md(path: Path, *, meta: dict, verdict: dict,
                       checkpoints: list[dict], events: list[dict],
                       errors: dict, tests: dict, gate: dict | None,
                       device: dict, gpu: dict, libs: dict,
                       limitations: list[str], env_doctor: dict | None) -> None:
    L: list[str] = []
    L.append("# Relatório forense de arranque — VYGO Android")
    L.append("")
    L.append(f"- Run: `{meta['run_id']}` · modo: **{meta['mode']}** · "
             f"gerado: {meta['generated_at']}")
    L.append(f"- Repo: `{meta.get('repo_commit', 'n/a')}` · APK: `{meta.get('apk', 'n/a')}`")
    L.append(f"- Veredito: **{verdict['verdict']}**")
    L.append("")
    L.append("## 1. Conclusão")
    lp = verdict["last_passed_checkpoint"]
    ff = verdict["first_failed_checkpoint"]
    if ff:
        L.append(f"**Primeiro checkpoint em falha:** `{ff['cp_id']}` — {ff['title']}")
        L.append(f"Subsistema indicativo: **{ff.get('fatal_subsystem') or ff['group']}**")
        for f in ff["fatal"][:3]:
            L.append(f"- Evidência: `{f}`")
    elif lp:
        L.append(f"Último checkpoint concluído com evidência: `{lp['cp_id']}` — {lp['title']}")
    else:
        L.append("Nenhum checkpoint de runtime com evidência positiva "
                 "(ambiente sem execução ou falha anterior ao primeiro marcador).")
    L.append("")
    if errors:
        L.append("## 2. Primeiros erros por categoria")
        for cat, items in errors.items():
            L.append(f"### {cat} ({len(items)})")
            for it in items[:5]:
                L.append(f"- `{it.get('ts','-')}` [{it.get('tag','-')}] {it.get('msg','')[:240]}")
            L.append("")
    else:
        L.append("## 2. Erros por categoria")
        L.append("Nenhum erro categorizado no log capturado.")
        L.append("")

    L.append("## 3. Checkpoints (secção 4 do 5B.4)")
    L.extend(_table_checkpoints(checkpoints))
    L.append("")

    L.append("## 4. Timeline de inicialização")
    L.append("```")
    for e in events[:80]:
        delta = f" Δ={e.get('delta_ms_from_previous_boot','')}ms" if e.get("delta_ms_from_previous_boot") else ""
        L.append(f"{e.get('ts','-')} {e['kind']:<20}{delta} {e['text'][:150]}")
    L.append("```")
    L.append("")

    L.append("## 5. Dispositivo / GPU / bibliotecas")
    L.append("```json")
    L.append(json.dumps({"device": device, "gpu": gpu, "loaded_libraries": libs},
                        ensure_ascii=False, indent=2)[:6000])
    L.append("```")
    L.append("")

    L.append("## 6. Resultados dos testes automatizados")
    L.append("```json")
    L.append(json.dumps(tests, ensure_ascii=False, indent=2)[:6000])
    L.append("```")
    L.append("")

    L.append("## 7. Gate estático do APK (offline)")
    if gate:
        L.append(f"Veredito: **{gate.get('verdict')}**")
        L.append("```json")
        L.append(json.dumps(gate.get("evidence", {}), ensure_ascii=False, indent=2))
        L.append("```")
        for abi, e in gate.get("abis", {}).items():
            L.append(f"- `{abi}`: NEEDED={', '.join(e.get('needed', []))} "
                     f"SDL_main={e.get('has_sdl_main')} JNI={e.get('has_jni')}")
    else:
        L.append("Sem APK analisado nesta run.")
    L.append("")

    L.append("## 8. Hipóteses não confirmadas e recomendação")
    subsys_hits = sorted({c.get("fatal_subsystem") for c in checkpoints
                          if c["status"] == "FAIL" and c.get("fatal_subsystem")})
    if subsys_hits:
        L.append("Hipóteses atuais (a confirmar com a próxima captura):")
        for s in subsys_hits:
            L.append(f"- {s}")
    L.append("""
Recomendação por veredito:
- `LOAD_FAILED_NATIVE_LIB`: confirmar `DT_NEEDED` (gate 5B.3) e símbolos
  importados com provider empacotado; ver `native_crash.txt`/`UnsatisfiedLinkError`.
- `CRASHED_AT_<cp>`: partir do checkpoint em falha; ler o stack em
  `native_crash.txt` e o tombstone em `tombstones/`.
- `BOOT_OK`: seguir para testes de UI (primeiro frame, orientação, pausa) e
  capturar `first_frame.png`.
- `STATIC_ONLY` / `NO_RUNTIME_EVIDENCE`: executar num runner com KVM ou num
  dispositivo físico ADB; não tratar compilação como validação.
""")

    L.append("## 9. Limitações declaradas (não inventadas)")
    if limitations:
        for lim in limitations:
            L.append(f"- {lim}")
    else:
        L.append("- (sem limitações registadas nesta run)")
    if env_doctor:
        feas = env_doctor.get("feasibility", {})
        L.append("")
        L.append("### Inventário do hospedeiro")
        L.append("```json")
        L.append(json.dumps(feas, ensure_ascii=False, indent=2)[:3000])
        L.append("```")
    L.append("")
    L.append("---")
    L.append("Gerado por `vygo-android-diagnostic` (Marco 5B.4). "
             "Resultados SKIPPED/INFO não equivalem a PASS.")
    path.write_text("\n".join(L), encoding="utf-8")


def ensure_placeholders(run_dir: Path, missing: list[str]) -> None:
    """Ficheiros exigidos mesmo quando a captura não ocorreu."""
    placeholders = {
        "startup_logcat.txt": "[sem captura de logcat: modo offline/dispositivo ausente]",
        "native_crash.txt": "[sem buffer crash: sem dispositivo ou sem crash]",
        "device_info.txt": "[device_info indisponível]",
        "gpu_info.txt": "[gpu_info indisponível]",
        "loaded_libraries.txt": "[loaded_libraries indisponível: processo não vivo]",
    }
    for name in missing:
        p = run_dir / name
        if not p.exists() and name in placeholders:
            p.write_text(placeholders[name] + "\n", encoding="utf-8")
    tdir = run_dir / "tombstones"
    tdir.mkdir(exist_ok=True)
    if not any(tdir.iterdir()):
        (tdir / "README.txt").write_text(
            "Sem tombstones extraídos (device de release sem root, ou sem crash nativo).\n",
            encoding="utf-8")
