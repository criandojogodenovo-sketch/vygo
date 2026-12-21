#!/usr/bin/env bash
# VYGO — compila os shaders GLSL para SPIR-V e gera headers C++ embutidos.
# Uso: bash compile_shaders.sh [glslang-bin] [outdir]
set -euo pipefail

GLSLANG="${1:-glslang}"
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
SRC_DIR="$SCRIPT_DIR/../assets/shaders/src"
OUT_DIR="${2:-$SCRIPT_DIR/../assets/shaders/generated}"

mkdir -p "$OUT_DIR"

# compila um shader para .spv e converte para header C++ (array uint32_t)
compile() {
    local src="$1" name="$2"
    "$GLSLANG" --target-env vulkan1.1 -V "$SRC_DIR/$src" -o "$OUT_DIR/$name.spv"
    python3 - "$OUT_DIR/$name.spv" "$OUT_DIR/$name.spv.h" "kVygo${name}Spv" << 'PYEOF'
import sys
path, out, name = sys.argv[1], sys.argv[2], sys.argv[3]
data = open(path, 'rb').read()
assert len(data) % 4 == 0, "SPIR-V deve ser multiplo de 4 bytes"
words = [int.from_bytes(data[i:i+4], 'little') for i in range(0, len(data), 4)]
with open(out, 'w') as f:
    f.write("// gerado por scripts/compile_shaders.sh — NAO EDITAR\n")
    f.write("#pragma once\n#include <cstdint>\n\n")
    f.write(f"inline constexpr uint32_t {name}[] = {{\n")
    for w in words:
        f.write(f"    0x{w:08x}u,\n")
    f.write("};\n\n")
    f.write(f"inline constexpr uint32_t {name}_wordCount = {len(words)};\n")
PYEOF
}

compile basic.vert BasicVert
compile basic.frag BasicFrag
compile line.vert  LineVert
compile line.frag  LineFrag
compile pbr.vert   PbrVert
compile pbr.frag   PbrFrag

echo "shaders compilados para $OUT_DIR:"
ls -la "$OUT_DIR"
