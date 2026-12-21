"""Gate estático do APK (secção 8: compilação ≠ funcionamento).

Funciona offline: não precisa de dispositivo. Verifica o que o linker do
Android vai exigir em runtime:
- ABIs empacotadas (arm64-v8a, x86_64);
- libc++_shared.so por ABI;
- DT_NEEDED com as libs NDK exigidas (5B.3);
- símbolos exportados SDL_main e JNI;
- atividade lançável (aadt badging, quando disponível);
- strings de diagnóstico ("FALHA CRITICA") presentes.
"""
from __future__ import annotations

import hashlib
import os
import re
import shutil
import subprocess
import zipfile
from pathlib import Path

REQUIRED_NEEDED = ["liblog.so", "libandroid.so", "libdl.so", "libvulkan.so",
                   "libEGL.so", "libGLESv2.so", "libc++_shared.so"]
ABIS = ["arm64-v8a", "x86_64"]
MAIN_SO = "lib/{abi}/libvygo-editor.so"
JNI_SYMBOL = "Java_com_vygo_engine_MainActivity_nativeSetProjectsTree"


def _tool(names: list[str]) -> str | None:
    env_ndk = os.environ.get("ANDROID_NDK_ROOT") or os.environ.get("ANDROID_NDK_HOME")
    candidates: list[Path] = []
    if env_ndk:
        bin_dir = Path(env_ndk) / "toolchains/llvm/prebuilt/linux-x86_64/bin"
        candidates += [bin_dir / n for n in names]
    for n in names:
        p = shutil.which(n)
        if p:
            candidates.append(Path(p))
    for c in candidates:
        if c.exists():
            return str(c)
    return None


def _run(argv: list[str]) -> subprocess.CompletedProcess | None:
    try:
        return subprocess.run(argv, text=True, capture_output=True, timeout=60)
    except (FileNotFoundError, subprocess.TimeoutExpired):
        return None


def _needed(so_path: Path) -> tuple[list[str], list[str]]:
    readelf = _tool(["llvm-readelf", "readelf"])
    if not readelf:
        return [], ["readelf indisponível (gate NEEDED SKIPPED)"]
    r = _run([readelf, "-d", str(so_path)])
    if not r or r.returncode != 0:
        return [], [(r.stderr if r else "readelf falhou").strip().splitlines()[:1][0]]
    needed = re.findall(r"NEEDED[^\[]*\[\s*([^\]]+)\]", r.stdout)
    return needed, []


def _defined_symbols(so_path: Path) -> tuple[set[str], list[str]]:
    nm = _tool(["llvm-nm", "nm"])
    if not nm:
        return set(), ["nm indisponível (gate de símbolos SKIPPED)"]
    r = _run([nm, "-D", "--defined-only", str(so_path)])
    if not r or r.returncode != 0:
        return set(), [(r.stderr if r else "nm falhou").strip()[:200]]
    return {line.split()[-1] for line in r.stdout.splitlines() if " T " in line}, []


def analyze(apk_path: str | Path) -> dict:
    apk_path = Path(apk_path)
    result: dict = {
        "apk": str(apk_path),
        "exists": apk_path.exists(),
        "sha256": None,
        "size_bytes": None,
        "abis": {},
        "evidence": {},
        "warnings": [],
        "skipped": [],
    }
    if not apk_path.exists():
        result["warnings"].append("APK não encontrado: " + str(apk_path))
        return result

    result["sha256"] = hashlib.sha256(apk_path.read_bytes()).hexdigest()
    result["size_bytes"] = apk_path.stat().st_size

    with zipfile.ZipFile(apk_path) as z:
        names = z.namelist()

    def has(rel: str) -> bool:
        return rel in names

    evidence: dict = {}
    for abi in ABIS:
        entry = {"main_so": has(MAIN_SO.format(abi=abi)),
                 "cxx_shared": has(f"lib/{abi}/libc++_shared.so"),
                 "needed": [], "missing_needed": [],
                 "has_sdl_main": False, "has_jni": False,
                 "warnings": []}
        so = MAIN_SO.format(abi=abi)
        if entry["main_so"]:
            with zipfile.ZipFile(apk_path) as z:
                data = z.read(so)
            tmp = Path(f"/tmp/vygate-{abi}.so")
            tmp.write_bytes(data)
            needed, warnings = _needed(tmp)
            entry["needed"] = needed
            entry["missing_needed"] = [n for n in REQUIRED_NEEDED
                                       if n not in needed and n != "libdl.so"]
            # libdl é opcional (dlopen pode vir do libc no NDK recente);
            # as restantes são críticas para loadLibrary.
            entry["missing_needed_strict"] = [n for n in REQUIRED_NEEDED
                                              if n not in needed]
            syms, swarn = _defined_symbols(tmp)
            entry["has_sdl_main"] = "SDL_main" in syms
            entry["has_jni"] = JNI_SYMBOL in syms
            entry["warnings"].extend(warnings + swarn)
            try:
                txt = data[:2_000_000].decode("utf-8", errors="ignore")
                entry["has_falha_critica_string"] = "FALHA CRITICA" in txt
            except Exception:
                entry["has_falha_critica_string"] = None
        result["abis"][abi] = entry

    a = result["abis"].get("arm64-v8a", {})
    x = result["abis"].get("x86_64", {})
    evidence["abi_arm64"] = bool(a.get("main_so"))
    evidence["abi_x86_64"] = bool(x.get("main_so"))
    evidence["stl_shared_packed"] = bool(a.get("cxx_shared")) and bool(x.get("cxx_shared"))
    evidence["dt_needed_ok"] = (
        not a.get("missing_needed_strict") and not x.get("missing_needed_strict")
    )
    evidence["sdl_main_symbol"] = bool(a.get("has_sdl_main"))
    evidence["jni_symbol"] = bool(a.get("has_jni"))

    aapt = _tool(["aapt", "aapt2"])
    launchable = None
    if aapt:
        r = _run([aapt, "dump", "badging", str(apk_path)])
        if r and r.returncode == 0:
            launchable = "launchable-activity: name='com.vygo.engine.MainActivity'" in r.stdout
    else:
        result["skipped"].append("aapt/aapt2 indisponível (atividade lançável não verificada offline)")
    evidence["launchable_activity"] = launchable  # None = não verificado

    result["evidence"] = evidence
    result["verdict"] = _verdict(evidence, result["abis"])
    return result


def _verdict(evidence: dict, abis: dict) -> str:
    critical = ["abi_arm64", "dt_needed_ok", "sdl_main_symbol", "jni_symbol"]
    if not all(evidence.get(k) for k in critical):
        return "GATE_FAIL"
    if evidence.get("launchable_activity") is False:
        return "GATE_FAIL"
    return "GATE_PASS"


def render(res: dict) -> str:
    lines = ["== Gate estático do APK ==", f"APK: {res['apk']}",
             f"SHA256: {res.get('sha256')}", f"Veredito: {res['verdict']}", ""]
    for abi, e in res["abis"].items():
        lines.append(f"[{abi}] libvygo-editor.so: {'presente' if e['main_so'] else 'AUSENTE'}")
        lines.append(f"        libc++_shared.so: {'presente' if e['cxx_shared'] else 'AUSENTE'}")
        lines.append(f"        NEEDED: {', '.join(e['needed']) or '(indisponível)'}")
        if e.get("missing_needed_strict"):
            lines.append(f"        FALTANDO: {', '.join(e['missing_needed_strict'])}")
        lines.append(f"        SDL_main={'SIM' if e.get('has_sdl_main') else 'NAO'} "
                     f"JNI={'SIM' if e.get('has_jni') else 'NAO'}")
        for w in e.get("warnings", []):
            lines.append(f"        aviso: {w}")
    lines.append("")
    for k, v in res["evidence"].items():
        lines.append(f"  {k:<24} {v}")
    for w in res.get("warnings", []):
        lines.append(f"aviso: {w}")
    for s in res.get("skipped", []):
        lines.append(f"skipped: {s}")
    return "\n".join(lines)
