# Testes da VYGO Engine

> Como testar, o que está coberto e o que não está.

## Executar

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j
cd build && ctest --output-on-failure

# sanitizers (desenvolvimento)
cmake -B build-asan -DCMAKE_BUILD_TYPE=Debug -DVYGO_ENABLE_ASAN=ON \
      && cmake --build build-asan -j && cd build-asan && ctest
```

## Suítes (CTest) — estado Marco 4

| Suíte | Testes | Âmbito |
|---|---|---|
| `core` | 9 | VCore: IDs estáveis, pool, relógio, eventos, matemática (M1) |
| `scene_script` | 11 | Cena+Lua+runtime integrados (M1) |
| `renderer` | 3 | Inicialização Vulkan honesta, degradação sem GPU (M1/M2) |
| `render_offscreen` | 6 | **Render real** com ICD: pixels validados, câmara, transformações, geometria (M2; auto-ignora sem Vulkan) |
| `editor` | 11 | Seleção, CRUD, nomes únicos, duplicação c/ subárvore, reparenting+ciclos, undo/redo, picking AABB, gizmos (picking/drag/rotate-scale finitos/cores), componentes unicidade (M3) |
| `assets` | 9 | Importação GLTF/GLB (multi-mesh/material/textura/hierarquia), GLB≡GLTF, inválidos/truncados, cache+reimport, V3D round-trip bit-a-bit, V3D corrompido, **render offscreen REAL de mesh importada com materiais/texturas**, carga repetida (M4) |
| `scene_serialization` | 10 | Round-trip completo, disco atómico, JSON corrompido, IDs duplicados, pai inexistente, ciclos, componentes desconhecidos, validação, projeto cria/abre/estrutura, projeto inexistente (M3) |

**Total: 67 testes, 7/7 suítes** (assets 12, scene_script 14, editor 15) — ver listas por suíte acima.

## Testes de renderização real (lavapipe)

`render_offscreen` requer um ICD Vulkan. Na CI (ubuntu-latest) instala
`mesa-vulkan-drivers` (lavapipe) e o teste corre com **renderização
real** (vkQueueSubmit, readback de pixels, asserções de cor por região).
Sem ICD, o teste **auto-ignora** (nunca fica vermelho por falta de GPU).

Local (sandbox sem root):
```bash
VK_ICD_FILENAMES=caminho/lvp_icd.json ctest -R render_offscreen
```

## Editor end-to-end (CI)

A CI corre o **editor completo** com janela (xvfb) + lavapipe:
1. `vygo-editor --project ... --frames 60` — arranca, cria projeto,
   renderiza 60 frames com UI, grava cena, encerra limpo.
2. Asserções no log: "render system pronto", "0 erros" no diagnóstico.
3. Screenshot PPM da janela real (`--screenshot`) validado por regiões
   (toolbar vermelha VYGO, painéis presentes, cubo no viewport).

## Cobertura por requisito (M3)

| Requisito do marco | Teste |
|---|---|
| Selecionar objetos | `editor_cria_seleciona_apaga`, `editor_picking_raio_aabb` |
| Criar/destruir | `editor_cria_seleciona_apaga` |
| Duplicar | `editor_duplica_com_subtree` (subárvore + transformações + nomes) |
| Reparenting | `editor_reparent_e_ciclos` (incl. ciclo recusado) |
| Transformações | `editor_undo_redo_transform`, `gizmo_drag_move_aplica_delta` |
| Componentes | `editor_componentes_unicidade` (add/dup recusada/remove) |
| Serialização | `vscene_roundtrip_completo`, `vscene_ficheiro_disco_atomico` |
| Ficheiros corrompidos | `vscene_json_corrompido`, `vscene_ids_duplicados_rejeitados`, `vscene_pai_inexistente_rejeitado`, `vscene_ciclo_rejeitado` |
| IDs estáveis | `core` (M1) + round-trip preserva relações por id |
| Persistência hierarquia | `vscene_roundtrip_completo` (pai/filho/câmara ativa) |
| Projetos | `projeto_cria_abre_estrutura`, `projeto_abrir_inexistente_falha_limpa` |

## Cobertura por requisito (M4)

| Requisito do marco | Teste |
|---|---|
| Importar GLTF | `import_gltf_multi_mesh_multi_material` |
| Importar GLB | `import_glb_same_as_gltf` |
| Múltiplas meshes/materiais | idem (2 submeshes, 2 materiais, fator azul) |
| Texturas (externas) | idem + upload no render offscreen |
| Hierarquia/transformações | idem (nodes com TRS; bounds ±1.25) |
| Assets inválidos/truncados | `import_invalid_rejected`, `v3d_corrupted_rejected` |
| Bounds | idem (min/max validados) |
| Cache | `assetmanager_import_cache_reimport`, `asset_load_same_path_single_entry` |
| Serialização V3D | `v3d_roundtrip` (bit-a-bit) |
| Libertação de recursos | `assetmanager_import_cache_reimport` (ReleaseUnused) |
| Integração VMeshRenderer | render offscreen: meshName de asset → 2 RenderItems PBR |
| Renderização Vulkan de mesh importada | `scene_renders_imported_asset_offscreen` (lavapipe, pixels validados) |

## Não coberto por testes automatizados (limitações honestas)

- **UI ImGui em si** (cliques em botões, drag&drop visual): validada
  pelos screenshots end-to-end na CI, não por unit tests.
- **Gestos táteis** (pinch): sem backend Android ainda (Marco 4).
- **Resize da janela durante o editor**: swapchain recriada é testada
  no M2 (offscreen); resize real da janela é manual.
- A fuga de 46 bytes reportada pelo ASan é **interna da libX11**
  (XOpenDisplay caches) — documentada no ADR-0005, não é nossa.
- Imagens incorporadas em GLB (embedded://) — a fixture usa uri externo;
  embedded fica para o M5 (documentado no ASSET_PIPELINE.md).
- Drag&drop visual no editor: validado pelos screenshots end-to-end,
  não por unit tests.
- **CI Windows/ASan (pendente M4)**: o job Linux (gcc) está verde com o
  pipeline completo; no Windows o teste `assets` termina com 0xc0000409
  e no ASan do runner um teste falha — ambos passam localmente (Linux
  sandbox + lavapipe). Diagnosticar no M5 com ambiente dedicado.

## Marco 5B.1 — Diagnóstico de arranque Android

O binário Android reporta cada etapa crítica no logcat com a tag
`VYGO` (e também em stderr, visível em `adb shell run-as`):

```
adb logcat -s VYGO SDL
```

Sequência esperada num arranque saudável:
1. `SDL_main: arranque VYGO Editor 0.1 (Android)`
2. `pasta de ficheiros: /storage/emulated/0/Android/data/com.vygo.engine/files`
3. `arranque: inicializar runtime (SDL3 + Vulkan)`
4. `runtime pronto. VYGO Engine — estado dos subsistemas ...`
5. `Vulkan ativo: render system pronto`
6. `projeto criado: .../MeuProjeto` (ou "aberto")
7. `extraindo fixtures embutidas para o projeto`
8. `asset demo importado com sucesso`
9. `ImGui Vulkan pronto` → `ciclo principal iniciado`

Qualquer `FALHA CRITICA: ...` identifica exatamente a etapa morta
(sem Vulkan/surface, pasta não gravável, etc.). Os testes de runtime
no dispositivo/emulador estão PENDING (sem emulador na sandbox do
desenvolvimento; ver ROADMAP 5B.1).
