# Pipeline de Assets da VYGO (Marco 4)

> Como um GLTF/GLB se torna num modelo renderizado no viewport, e como
> a VYGO o mantém entre sessões. Código: `engine/VAssets` + integração
> em `VRenderer/SceneRenderer`.

## Fluxo completo (implementado e testado)

```
GLTF/GLB (ficheiro do projeto)
  │  va::AssetManager::ImportModel(path)
  ▼
va::ImportGltf (cgltf)  ── erro → AssetEntry{Failed, msg} (não derruba nada)
  │  valida: parse → buffers (uris relativas ao ficheiro) → validate
  │  extrai: posições/normais/UV/tangentes, índices (offsets absolutos),
  │         submeshes por primitive, materiais PBR + TextureRefs,
  │         nodes com TRS (hierarquia preservada)
  ▼
va::ImportedModel (RAM, cache por caminho relativo)
  │  vr::SceneRenderer::EnsureAssetUploaded(path)  [uma vez; cacheado]
  ▼
MeshPNU (VertexPNU: pos+normal+uv, 32B) ──► RenderSystem::UploadMeshPNU
TexturePool.Upload (RGBA8 → staging → image GPU)   por TextureRef
RenderSystem::CreateMaterial (UBO fatores + descriptor set 4 samplers)
  ▼
RenderItem por submesh (materialId, submeshRange)
  ▼
Pipeline PBR (Cook-Torrance GGX) — DrawPbrItems no RenderFrame
```

## Módulo VAssets

- **`AssetManager`** — dono do ciclo: `BindProject(root)` (tudo relativo
  ao projeto, nunca caminhos absolutos de máquina), `ImportModel(path)`,
  `Get(handle)`, `Find(path)`, `ReleaseUnused()`, `ApproxMemoryBytes()`.
  Cache por caminho; reimport se o mtime do fonte muda; entradas
  `Failed` mantêm o erro (evita re-tentar por frame).
- **`AssetHandle`** — {index, generation} estável (padrão ObjectId).
- **`AssetEntry`** — estado (Ready/Failed/Loading), path, sourcePath,
  mtime, `shared_ptr<ImportedModel>`, erro.
- **`GltfImporter`** — cgltf→ImportedModel (ADR-0011). Erros com
  `[ficheiro] import 'etapa': causa`.
- **`V3dFormat`** — `.v3d`+`.v3db` (ADR-0012): `v3d::Save(model, path)`
  / `v3d::Load(path, &model)` com validação total.
- **`AssetPath`** — normalização ('/' sempre), Join/Parent/Stem/Ext.

## O que o editor faz (real, testado end-to-end)

1. Arranque: `AssetManager.BindProject(projeto)`.
2. Painel **Assets** (docked baixo-esquerda): lista entradas com estado
   (`*` pronto / `x` falhado + erro), importa por caminho, drag&drop.
3. Drop de asset na hierarquia (ou duplo clique no browser) →
   `EditorUI::InstantiateModelToScene`: um VObject por node do modelo
   (hierarquia pai/filho preservada), VTransform com o TRS do node,
   VMeshRenderer com `meshName = caminho do asset`.
4. `.vscene` grava os VObjects com esse `meshName`; reabrir o projeto
   reimporta o asset (cache) e a cena volta intacta — **validado**:
   5 objetos gravados → "cena carregada: 5 objetos" na sessão seguinte.
5. Inspector: secção **Material (asset PBR)** por modelo — fatores
   editáveis ao vivo (`UpdateMaterialFactors` reescreve o UBO no
   próximo frame), texturas listadas por slot.

## Renderer (ver RENDERER.md)

- **`VertexPNU`** (32B) + pipeline `pbr.vert/frag` (push constants +
  set 0: UBO material + 4 samplers).
- **`TexturePool`** (RAII, dono das images/views/samplers) — uploads
  deduplicados por nome, memória aproximada reportável.
- **Materiais** — `GpuMaterial`: fatores + ids de textura por slot;
  `CreateMaterial/UpdateMaterialFactors/DestroyMaterial`.
- Draws PBR após os clássicos, dentro do mesmo render pass.

## Streaming e desempenho (fundação real)

- Uploads acontecem **uma vez** por asset (`EnsureAssetUploaded` cacheia
  por caminho) — nunca por frame.
- MeshData SoA no disco = SoA em RAM: loads futuros são memcpy por canal.
- `ReleaseUnused()` liberta modelos sem utilizadores; `ApproxMemoryBytes`
  para painéis/diagnóstico.
- Limites hostis validados antes de alocar (vértices >100M recusados;
  texturas >16384² recusadas; tamanhos de blob exatos).
- Assíncrono real (threads) fica para marco posterior — a arquitetura
  (cache por caminho + uploads únicos) já o suporta sem reescrita.

## Diagnóstico (VDiagnostics, módulo Assets)

- `Assets/1` info: importado (path, verts, submeshes).
- `Assets/2` erro: import falhou (path + causa).
- `Renderer/40` warning: pipeline PBR indisponível (degradação).

## Limitações conhecidas (honestas)

- **Imagens incorporadas** (`embedded://` de GLB) não suportadas no M4 —
  a fixture usa uri externo; importador de disco vem no M5.
- V3D em disco é **escrito/lido** pela API (`v3d::Save/Load`) e
  testado (round-trip bit-a-bit), mas o fluxo do editor usa o cache em
  RAM da importação (não persiste .v3d automaticamente) — liga-se ao
  importar-em-disco no M5.
- Sem mips/aniso; 1 sample; luz direcional fixa no shader (constantes).
- Occlusion texture lida mas não usada no shader (slot reservado).
- Sem tangent-space real (normal map usa base ortonormal por vértice) —
  tangentes importadas mas não usadas ainda.
