# Formato V3D v1 (`.v3d` + `.v3db`)

> A representação própria da VYGO para modelos. ADR-0012 (porquê
> manifesto textual + blob binário). Extensões: `.v3d` (manifesto),
> `.v3db` (binário) — viajam sempre em par, no mesmo diretório.

## `.v3d` — manifesto (JSON, editável)

```json
{
  "vygo_v3d": true,
  "version": 1,
  "name": "duas_caixas",
  "binary": "duas_caixas.v3db",
  "vertexCount": 96,
  "indexCount": 144,
  "channels": 3,
  "bounds": { "min": [-1.25, 0.0, -0.5], "max": [1.25, 1.0, 0.5] },
  "submeshes": [
    { "firstIndex": 0,   "indexCount": 72, "material": 0, "name": "CaixaA" },
    { "firstIndex": 72,  "indexCount": 72, "material": 1, "name": "CaixaB" }
  ],
  "materials": [
    {
      "name": "mat_textura",
      "baseColor": [1.0, 1.0, 1.0, 1.0],
      "emissive": [0.0, 0.0, 0.0],
      "metallic": 0.1, "roughness": 0.5, "doubleSided": false,
      "textures": [
        { "slot": "baseColor", "path": "checker.png", "uvSet": 0 }
      ]
    }
  ],
  "nodes": [
    { "name": "CaixaA", "position": [0,0,0], "rotation": [0,0,0,1],
      "scale": [1,1,1], "submeshStart": 0, "submeshCount": 1,
      "children": [] }
  ],
  "roots": [0, 1]
}
```

### Campos

| Campo | Regra |
|---|---|
| `vygo_v3d` | marcador obrigatório (rejeita não-V3D) |
| `version` | 1; superior → erro claro (compatibilidade futura) |
| `binary` | nome do .v3db ao lado do manifesto (nunca caminho absoluto) |
| `channels` | bits: 1=normais, 2=UV, 4=tangentes (o binário tem de bater) |
| `submeshes[].material` | índice em `materials` |
| `textures[].slot` | baseColor/normal/metallicRoughness/emissive/occlusion |
| `nodes`/`roots` | hierarquia preservada do import (índices; pré-ordem não exigida) |

## `.v3db` — binário (little-endian, alinhado a 4)

```
offset 0:  magic 'V3DB' (u32)         0x42334456
offset 4:  version (u32)             1
offset 8:  vertexCount (u32)         tem de bater com o manifesto
offset 12: indexCount (u32)          idem
offset 16: channelFlags (u32)        idem (bits como channels)
offset 20: pad (u32)                 0
offset 24: posições   f32 × 3 × vertexCount
           [normais   f32 × 3 × vertexCount]   se bit 1
           [UV        f32 × 2 × vertexCount]   se bit 2
           [tangentes f32 × 4 × vertexCount]   se bit 4
           índices    u32 × indexCount
```

O tamanho total é calculável analiticamente; o loader rejeita
qualquer divergência (corrupção/truncamento).

## Validação (Load — testada)

1. JSON válido + marcador + versão ≤ suportada.
2. `vertexCount`/`indexCount` > 0 e `vertexCount` ≤ 100M (anti-hostil).
3. Submeshes dentro do intervalo de índices; `material` válido.
4. Blob: magic, versão, **contagens e canais idênticos ao manifesto**,
   tamanho exato (recusa truncados — teste dedicado).
5. Pós-load: `MeshData::Validate` (canais consistentes, índices no
   intervalo, bounds válidos).

Escrita **atómica** por ficheiro (`.tmp` + rename POSIX).

## Migração futura

v1→v2: ler manifesto, transformar campos, regravar — o blob normalmente
nem muda (é isso que separar dados de metadados compra).
