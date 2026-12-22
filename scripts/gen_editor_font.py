#!/usr/bin/env python3
"""VYGO — gera engine/VEditor/Source/vygo_editor_font.h

Embute a LiberationSans-Bold.ttf (licença SIL OFL — livre para embutir)
como array de bytes, para o ImGui usar uma fonte escalável real em vez
da ProggyClean 13px fixa (bitmaps nítidos por DPI, Marco 6).

Subconjunto com pyftsubset (fontTools, já no sandbox): ASCII impressível
+ latin-1 acentos PT — o editor é todo ASCII/PT; o TTF completo (414KB)
reduz para ~12KB.
"""
import pathlib
import subprocess
import tempfile

SRC = pathlib.Path(
    "/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf")
OUT = pathlib.Path(__file__).resolve().parent.parent / \
    "engine" / "VEditor" / "Include" / "VEditor" / "vygo_editor_font.h"


def c_bytes(data: bytes) -> str:
    # 16 por linha
    out = []
    for i in range(0, len(data), 16):
        out.append("    " + ", ".join(str(b) for b in data[i:i + 16]) + ",")
    return "\n".join(out).rstrip(",")


def subset() -> bytes:
    with tempfile.NamedTemporaryFile(suffix=".ttf") as tmp:
        subprocess.run([
            "pyftsubset", str(SRC),
            f"--output-file={tmp.name}",
            "--unicodes=U+0020-007E,U+00A0-00FF",
            "--layout-features=",
            "--no-hinting",
            "--desubroutinize",
        ], check=True, capture_output=True)
        return pathlib.Path(tmp.name).read_bytes()


def main() -> int:
    data = subset()
    header = f"""// VYGO Engine — engine/VEditor/Source/vygo_editor_font.h
// GERADO por scripts/gen_editor_font.py — NÃO EDITAR.
// LiberationSans-Bold.ttf (SIL Open Font License 1.1; redistribuível e
// embutível sem restrição). Subconjunto: ASCII + Latin-1 (pyftsubset).
// Uso: ImGui AddFontFromMemoryTTF (Marco 6: fonte escalável por DPI; a
// ProggyClean 13px fixa ficava ~5px num telemóvel e ~2x grande em 4K).
#ifndef VYGO_EDITOR_FONT_H
#define VYGO_EDITOR_FONT_H
#include <cstddef>
namespace vygo {{ namespace ved {{
inline constexpr unsigned char kEditorFontTtf[{len(data)}] = {{
{c_bytes(data)}
}};
inline constexpr size_t kEditorFontTtfSize = sizeof(kEditorFontTtf);
}}}} // namespace vygo::ved
#endif // VYGO_EDITOR_FONT_H
"""
    OUT.write_text(header, encoding="utf-8")
    print(f"OK {OUT} ({len(data)} bytes)")


if __name__ == "__main__":
    raise SystemExit(main())
