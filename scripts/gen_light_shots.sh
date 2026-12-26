#!/usr/bin/env bash
# VYGO — A4: gera cenas de evidência de ILUMINAÇÃO (direccional,
# pontual, foco) e captura screenshots com o editor em modo offscreen
# (lavapipe na CI; qualquer GPU Vulkan local).
# Uso: bash scripts/gen_light_shots.sh <pasta-out> [binário-do-editor]
set -euo pipefail

OUT="${1:-/tmp/light_shots}"
EDITOR_BIN="${2:-./build/runtime/vygo-editor}"
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
REPO="$SCRIPT_DIR/.."

mkdir -p "$OUT"

# cena com UMA luz do tipo pedido + 3 objectos (grelha de chão do editor)
# formato .vscene do serializer: cada objecto PRECISA de "id" (u64,
# únicos) e "name" — ver SceneSerializer.cpp (validação 'objeto invalido')
make_scene() { # $1=nome $2=json-da-luz $3=ficheiro
    mkdir -p "$(dirname "$3")"
    cat > "$3" <<EOF
{"vygo_scene":true,"version":1,"name":"$1","objects":[
 {"id":1,"name":"Cubo","parent":null,"components":[
   {"type":"VTransform","position":[0,0.5,0]},
   {"type":"VMeshRenderer","mesh":"cube"}]},
 {"id":2,"name":"Esfera","parent":null,"components":[
   {"type":"VTransform","position":[1.6,0.5,-0.8]},
   {"type":"VMeshRenderer","mesh":"sphere"}]},
 {"id":3,"name":"Torus","parent":null,"components":[
   {"type":"VTransform","position":[-1.6,0.5,-0.8]},
   {"type":"VMeshRenderer","mesh":"torus"}]},
 {"id":4,"name":"MainCamera","parent":null,"components":[
   {"type":"VTransform","position":[0,2,5]},
   {"type":"VCamera","fov":60,"near":0.1,"far":10000}]},
 {"id":6,"name":"Chao","parent":null,"components":[
   {"type":"VTransform","position":[0,0,0],"scale":[8,1,8]},
   {"type":"VMeshRenderer","mesh":"plane"}]},
 $2]}
EOF
}

# luz DIRECCIONAL (Sol)
make_scene "LuzDireccional" \
 '{"id":5,"name":"Sol","parent":null,"components":[
   {"type":"VTransform","position":[0,4,0]},
   {"type":"VLight","lightType":0,"color":[1,0.98,0.9],"intensity":1.2,
    "direction":[0.45,-0.8,-0.4],"enabled":true}]}' \
 "$OUT/dir_proj/Scenes/Main.vscene"

# luz PONTUAL
make_scene "LuzPontual" \
 '{"id":5,"name":"Lampada","parent":null,"components":[
   {"type":"VTransform","position":[0,2.2,1.2]},
   {"type":"VLight","lightType":1,"color":[0.35,0.55,1.0],"intensity":2.2,
    "range":9,"enabled":true}]}' \
 "$OUT/point_proj/Scenes/Main.vscene"

# luz FOCO (spot)
make_scene "LuzFoco" \
 '{"id":5,"name":"Foco","parent":null,"components":[
   {"type":"VTransform","position":[0,3.4,0.6]},
   {"type":"VLight","lightType":2,"color":[1,0.75,0.45],"intensity":3.0,
    "range":14,"innerCutoff":22,"outerCutoff":34,
    "direction":[0,-1,-0.25],"enabled":true}]}' \
 "$OUT/spot_proj/Scenes/Main.vscene"

# manifesto mínimo por projecto (o editor abre e grava)
for p in dir point spot; do
    mkdir -p "$OUT/${p}_proj"
    cat > "$OUT/${p}_proj/project.vygo" <<EOF
{"vygo_project":true,"version":1,"name":"Light$p","activeScene":"Main",
 "scenes":[{"name":"Main","path":"Scenes/Main.vscene"}]}
EOF
done

# capturas (offscreen via xvfb; o editor grava .ppm)
cd "$REPO"
for p in dir point spot; do
    cp -r "$OUT/${p}_proj" "/tmp/vygo_shot_$p"
    xvfb-run -a "$EDITOR_BIN" --project "/tmp/vygo_shot_$p" \
        --frames 30 --no-color --screenshot "$OUT/luz_$p.ppm" \
        > "$OUT/luz_$p.log" 2>&1 || { echo "AVISO: captura $p falhou"; }
    test -s "$OUT/luz_$p.ppm" && echo "OK: $OUT/luz_$p.ppm" \
        || echo "ERRO: $OUT/luz_$p.ppm vazio"
done
echo "capturas de luz em $OUT"
