# ADR-0012 — Formato V3D: manifesto textual + blobs binários

**Estado**: aceite · **Data**: 2026-12-21

## Contexto

O formato próprio `.v3d` precisa de ser leve, versionado, rápido de
carregar e preparado para streaming. A preferência do projeto é manter
metadados legíveis/editáveis. Comparação exigida antes de decidir:

## Alternativas analisadas

| Opção | Leitura/edição | Velocidade load | Memória | Streaming | Veredicto |
|---|---|---|---|---|---|
| **A: JSON textual completo** (vértices como arrays JSON) | excelente | **péssimo** (parse de milhões de floats; 3-10× maior que binário) | cópias intermédias do parser | não | rejeitado |
| **B: binário único compacto** (tudo num .v3d) | nenhuma (opaco) | excelente | direto (mmap possível) | parcial (header no início) | rejeitado: sem difs, edição impossível |
| **C: manifesto textual + blob separado** | manifesto sim; dados não | excelente (memcpy do blob) | direto | **sim** (manifesto lê primeiro; blob carrega sob demanda) | **escolhido** |

**Decisão: C** — `<model>.v3d` (JSON manifesto: layouts, bounds,
submeshes, materiais, nodes, caminho do blob) + `<model>.v3db`
(binário: header + blocos de canal SoA + índices).

## Estrutura v1 (ver docs/V3D_FORMAT.md)

**.v3d (manifesto)**: JSON com `vygo_v3d`, `version`, `binary`
(nome do .v3db), `vertexCount`, `indexCount`, `channels` (bits:
normais/UV/tangentes), `bounds`, `submeshes[]` (firstIndex/count/
material), `materials[]` (PBR + TextureRefs), `nodes[]` + `roots[]`.

**.v3db (binário)**: header 24 bytes (`V3DB` magic, version,
vertexCount, indexCount, channelFlags, pad) seguido de:
posições f32×3N → [normais f32×3N] → [UV f32×2N] → [tangentes f32×4N] →
índices u32×I. Alinhamento a 4 bytes; little-endian.

## Porquê esta forma

- **SoA no blob = SoA no MeshData**: load é `memcpy` direto por canal —
  zero re-pack (fundação de streaming).
- Manifesto editável à mão (renomear materiais, ajustar submeshes)
  sem tocar nos vértices.
- Diferenças de git mostram mudanças estruturais; o blob muda pouco
  entre revisões cosméticas do manifesto.
- Validação cruzada manifesto↔blob: contagens/canais têm de bater —
  deteção de corrupção com tamanho exato esperado.

## Segurança (implementada e testada)

- magic/versão validados; versão futura recusada com mensagem.
- `vertexCount` absurdo (>100M) recusado antes de alocar.
- Tamanho do blob calculado analiticamente e comparado ao real —
  truncados rejeitados (teste dedicado).
- Escrita atómica por ficheiro (tmp+rename).
- Índices/submeshes validados contra intervalos após load.

## Consequências

+ Loads futuros (M5) podem adiar o blob (só manifesto) — streaming real.
+ Mesa: migração de v1→v2 = ler manifesto, converter, regravar (dados
  binários inalterados na maioria dos casos).
- Dois ficheiros por modelo (aceitável; o par viaja junto).
