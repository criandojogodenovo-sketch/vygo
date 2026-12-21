#!/usr/bin/env python3
"""VYGO — gera runtime/android/vygo_android_fixtures.h

Embutide as fixtures de demonstração (tests/fixtures/generated) no binário
para Android: na 1ª execução são extraídas para <filesDir>/MeuProjeto/
Assets/Imported/ (caminho gravável), eliminando a dependência do
VYGO_EDITOR_FIXTURES em disco (que no APK não é empacotado).
"""
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
FIX = ROOT / "tests" / "fixtures" / "generated"
OUT = ROOT / "runtime" / "android" / "vygo_android_fixtures.h"

FILES = ["duas_caixas.glb", "duas_caixas.gltf", "duas_caixas.bin",
         "checker.png"]

def c_bytes(data: bytes) -> str:
    return ", ".join(str(b) for b in data)

def main() -> int:
    lines = [
        "// VYGO Engine — runtime/android/vygo_android_fixtures.h",
        "// GERADO por scripts/gen_android_fixtures.py — NÃO EDITAR.",
        "// Fixtures de demonstração embutidas (5B.1): extraídas na 1ª",
        "// execução para <filesDir>/MeuProjeto/Assets/Imported/.",
        "#pragma once",
        "#include <cstddef>",
        "#include <cstdint>",
        "",
        "namespace vygo::vp {",
        "",
        "struct EmbeddedFixture",
        "{",
        "    const char*    name;",
        "    const uint8_t* data;",
        "    size_t         size;",
        "};",
        "",
    ]
    entries = []
    for name in FILES:
        src = FIX / name
        if not src.exists():
            print(f"ERRO: falta {src}", file=sys.stderr)
            return 1
        data = src.read_bytes()
        ident = name.replace(".", "_").replace("-", "_")
        lines.append(f"// {name} ({len(data)} bytes)")
        lines.append(f"static const uint8_t kFx_{ident}[] = {{{c_bytes(data)}}};")
        lines.append("")
        entries.append((name, ident, len(data)))

    lines.append("/// Todas as fixtures embutidas (termina com {nullptr}).")
    lines.append("static const EmbeddedFixture kEmbeddedFixtures[] = {")
    for name, ident, _ in entries:
        lines.append(f'    {{"{name}", kFx_{ident}, sizeof(kFx_{ident})}},')
    lines.append("    {nullptr, nullptr, 0},")
    lines.append("};")
    lines.append("")
    lines.append("} // namespace vygo::vp")
    lines.append("")
    OUT.write_text("\n".join(lines))
    print(f"OK: {OUT} ({OUT.stat().st_size} bytes)")
    return 0

if __name__ == "__main__":
    sys.exit(main())
