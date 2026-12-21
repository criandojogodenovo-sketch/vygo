#!/usr/bin/env python3
"""Gera fixtures GLTF/GLB de teste (CC0 — criadas por este script).
Modelo: "caixa" com 2 submeshes/materiais + textura quadriculada PNG
gerada programaticamente (sem dados de terceiros)."""
import json, struct, math, os, zlib

OUT = os.path.join(os.path.dirname(__file__), "generated")
os.makedirs(OUT, exist_ok=True)

# ---- geometria: 2 cubos lado-a-lado (um por material)
def cube(cx, cy, cz, s):
    v, n, uv, idx = [], [], [], []
    # 6 faces com normais e UVs
    quads = [
        ((-1,-1,-1),(1,-1,-1),(-1,1,-1),(1,1,-1), (0,0,-1)),  # back z-
        ((1,-1,1),(-1,-1,1),(1,1,1),(-1,1,1),   (0,0,1)),   # front z+
        ((-1,-1,1),(-1,-1,-1),(-1,1,1),(-1,1,-1),( -1,0,0)), # left
        ((1,-1,-1),(1,-1,1),(1,1,-1),(1,1,1),   (1,0,0)),   # right
        ((-1,1,-1),(1,1,-1),(-1,1,1),(1,1,1),   (0,1,0)),   # top
        ((-1,-1,1),(1,-1,1),(-1,-1,-1),(1,-1,-1),(0,-1,0)), # bottom
    ]
    base = 0
    for (a, b, c, d, nrm) in quads:
        # canto -> (pos, uv)
        corners = [(a,(0,0)), (b,(1,0)), (c,(0,1)), (d,(1,1))]
        for (pt, (u, w)) in corners:
            v += [(cx+pt[0]*s, cy+pt[1]*s, cz+pt[2]*s)]
            n += [nrm]
            uv += [(u, w)]
        idx += [base, base+1, base+2, base+2, base+1, base+3]
        base += 4
    return v, n, uv, idx

v1, n1, uv1, i1 = cube(-0.75, 0.5, 0, 0.5)
v2, n2, uv2, i2 = cube(0.75, 0.5, 0, 0.5)

# binário de acessores (float LE)
def acc_f32(arrays, per):
    out = b""
    for a in arrays:          # a é lista de pontos (tuplos)
        for pt in a:          # achatar
            for x in pt: out += struct.pack("<f", float(x))
    return out

pos = acc_f32([v1+v2], 3)
nrm = acc_f32([n1+n2], 3)
uvb = acc_f32([uv1+uv2], 2)
idx = b"".join(struct.pack("<I", i) for i in (i1+i2))

buffer = pos + nrm + uvb + idx
padding = (4 - len(buffer) % 4) % 4
buffer += b"\x00" * padding

# textura quadriculada 64x64 RGBA (PNG)
def png_rgba(w, h, fn):
    raw = b""
    for y in range(h):
        raw += b"\x00"  # filtro none
        for x in range(w):
            r,g,b,a = fn(x, y)
            raw += bytes([r,g,b,a])
    def chunk(typ, data):
        c = struct.pack(">I", len(data)) + typ + data
        return c + struct.pack(">I", zlib.crc32(typ + data) & 0xFFFFFFFF)
    ihdr = struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr)
            + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))

tex = png_rgba(64, 64, lambda x, y: (
    200 if (x//8 + y//8) % 2 == 0 else 40,   # r
    40,                                        # g
    40 if (x//8 + y//8) % 2 == 0 else 200,   # b
    255))
open(os.path.join(OUT, "checker.png"), "wb").write(tex)

# material 1 usa textura; material 2 só fatores
mats = [
    {"name": "mat_textura", "pbrMetallicRoughness": {
        "baseColorTexture": {"index": 0},
        "metallicFactor": 0.1, "roughnessFactor": 0.5}},
    {"name": "mat_azul", "pbrMetallicRoughness": {
        "baseColorFactor": [0.2, 0.4, 0.9, 1.0],
        "metallicFactor": 0.0, "roughnessFactor": 0.8}},
]
textures = [{"source": 0}]
images = [{"uri": "checker.png"}]

gltf = {
    "asset": {"version": "2.0", "generator": "vygo_fixture"},
    "scene": 0,
    "scenes": [{"nodes": [0, 1]}],
    "nodes": [
        {"name": "CaixaA", "mesh": 0},
        {"name": "CaixaB", "mesh": 1},
    ],
    "meshes": [
        {"name": "caixaA", "primitives": [{"attributes": {"POSITION":0,"NORMAL":1,"TEXCOORD_0":2}, "indices": 3, "material": 0}]},
        {"name": "caixaB", "primitives": [{"attributes": {"POSITION":0,"NORMAL":1,"TEXCOORD_0":2}, "indices": 3, "material": 1}]},
    ],
    "materials": mats,
    "textures": textures,
    "images": images,
    "buffers": [{"byteLength": len(buffer)}],
    "bufferViews": [
        {"buffer": 0, "byteOffset": 0, "byteLength": len(pos)},
        {"buffer": 0, "byteOffset": len(pos), "byteLength": len(nrm)},
        {"buffer": 0, "byteOffset": len(pos)+len(nrm), "byteLength": len(uvb)},
        {"buffer": 0, "byteOffset": len(pos)+len(nrm)+len(uvb), "byteLength": len(idx)},
        {"buffer": 0, "byteOffset": len(buffer), "byteLength": 0, "mimeType": "image/png"},  # unused
    ],
    "accessors": [
        {"bufferView": 0, "componentType": 5126, "count": len(v1+v2), "type": "VEC3"},
        {"bufferView": 1, "componentType": 5126, "count": len(n1+n2), "type": "VEC3"},
        {"bufferView": 2, "componentType": 5126, "count": len(uv1+uv2), "type": "VEC2"},
        {"bufferView": 3, "componentType": 5125, "count": len(i1+i2), "type": "SCALAR"},
    ],
}

# ---- .gltf com buffer externo
open(os.path.join(OUT, "duas_caixas.bin"), "wb").write(buffer)
gltf["buffers"][0]["uri"] = "duas_caixas.bin"
with open(os.path.join(OUT, "duas_caixas.gltf"), "w") as f:
    json.dump(gltf, f, indent=1)

# ---- .glb: JSON + BIN chunks
json_bytes = json.dumps(gltf).encode()
json_bytes += b" " * ((4 - len(json_bytes) % 4) % 4)
bin_chunk = buffer + b"\x00" * ((4 - len(buffer) % 4) % 4)
glb = (b"glTF" + struct.pack("<II", 2, 12 + 8 + len(json_bytes) + 8 + len(bin_chunk))
       + struct.pack("<II", len(json_bytes), 0x4E4F534A) + json_bytes
       + struct.pack("<II", len(bin_chunk), 0x004E4942) + bin_chunk)
open(os.path.join(OUT, "duas_caixas.glb"), "wb").write(glb)

# textura externa referenciada por uri — copiar para OUT (mesma pasta)
print("fixtures geradas em", OUT)
