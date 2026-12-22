#!/usr/bin/env bash
# MARCO 6 — screenshots de referência do editor em 3 modos:
#   landscape (1280x640), portrait (640x1280), desktop (1920x1040)
# Requer: build Release pronto, Xvfb manual (xauth ausente no sandbox),
# ICD lavapipe, PIL para converter PPM->PNG.
set -uo pipefail
cd /home/z/my-project/vygo
export PATH="/home/z/.venv/bin:$PATH"
export LD_LIBRARY_PATH="/home/z/tools/sysroot/usr/lib/x86_64-linux-gnu:/usr/lib/x86_64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export VK_ICD_FILENAMES=/home/z/my-project/tools/vulkan-icd/lvp_icd.json

OUT=/home/z/my-project/download/screenshots
mkdir -p "$OUT"
mkdir -p /tmp/.X11-unix

shot() { # $1=geo $2=nome
  local geo="$1" name="$2"
  (Xvfb :99 -screen 0 "${geo}x24" >/tmp/xvfb-$name.log 2>&1 &)
  sleep 1.2
  rm -rf "/tmp/m6proj-$name"
  DISPLAY=:99 ./build/runtime/vygo-editor \
      --project "/tmp/m6proj-$name" --frames 30 --win "$geo" \
      --screenshot "$OUT/m6-$name.ppm" >/tmp/ed-$name.log 2>&1
  local rc=$?
  pkill -f "Xvfb :99" 2>/dev/null
  sleep 0.4
  if [ $rc -ne 0 ] || [ ! -s "$OUT/m6-$name.ppm" ]; then
    echo "FALHOU $name (rc=$rc)"; tail -5 /tmp/ed-$name.log; return 1
  fi
  python3 - "$OUT/m6-$name.ppm" "$OUT/m6-$name.png" <<'PY'
import sys
from PIL import Image
im = Image.open(sys.argv[1])
im.save(sys.argv[2])
print(f"{sys.argv[2]}: {im.size}")
PY
  rm -f "$OUT/m6-$name.ppm"
  echo "OK $name"
}

shot 1280x640  landscape || exit 1
shot 640x1280  portrait  || exit 1
shot 1920x1040 desktop   || exit 1
echo "screenshots em $OUT"
