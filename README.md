# VYGO Engine

Engine 3D multiplataforma em C++20 com renderização Vulkan, editor 3D
próprio, pipeline de assets GLTF/GLB e scripting Lua 5.4. Em
desenvolvimento ativo — **Marco 4 (pipeline de assets) concluído**.

| | |
|---|---|
| Linguagem do núcleo | C++20 |
| Gráficos | Vulkan 1.1 (único backend; sem OpenGL) |
| Janela/Input | SDL3 (desktop) · ANativeActivity (Android, marco 5) |
| Editor | VYGO Editor 3D (ImGui com tema próprio) |
| Scripting | Lua 5.4 com API própria `VYGO.*` |
| Build | CMake ≥ 3.24 |
| Plataformas alvo | Android (NDK), Windows, Linux |

## Estado real (Marco 4 — Pipeline de Assets)

O que **funciona hoje**, validado com execução real (lavapipe/llvmpipe +
janela X11 virtual) e 50 testes automatizados em 6 suítes:

- **VYGO Editor 3D** (`vygo-editor`): janela com **hierarquia**
  (árvore, seleção, renomeação, drag&drop reparenting, menu de
  contexto), **inspector** (posição/rotação/escala com validação,
  componentes), **toolbar** com identidade grafite/vermelho VYGO e
  **janela de adicionar componentes** com pesquisa e categorias.
- **Gizmos 3D interativos reais**: Move (setas), Rotate (círculos),
  Scale (eixos com ponta) — picking por raio, arrasto com projeção em
  plano, Local/Global, undo/redo, eixos XYZ nas cores canónicas com
  destaque âmbar do eixo ativo.
- **Projetos e cenas**: criação da estrutura padrão (`project.vygo`,
  `Scenes/`, `Scripts/`, `Assets/...`), abertura, gravação; cenas em
  **`.vscene` JSON legível** versionado com escrita atómica e validação
  completa (JSON corrompido, IDs duplicados, pais inexistentes, ciclos,
  componentes futuros ignorados sem falha).
- **Seleção/picking** no viewport (raycast AABB) sincronizada com a
  hierarquia; duplicação de subárvore; undo/redo de transformações.
- **Pipeline de assets completo (M4)**: importação **GLTF 2.0/GLB**
  (cgltf — ADR-0011) com meshes, normais, UV, tangentes, índices,
  materiais PBR e **hierarquia de nodes preservada**; fixtures de teste
  geradas por script (CC0). Instanciar na cena cria um VObject por node
  (drag&drop do painel Assets ou duplo-clique).
- **Renderização PBR real**: novo pipeline `VertexPNU` (pos+normal+uv),
  Cook-Torrance GGX (metallic-roughness), materiais com **UBO +
  descriptor sets** e **texturas** (baseColor/normal/metal-rough/
  emissive) via `TexturePool` (uploads únicos, cache, RAII). Fatores
  editáveis ao vivo no Inspector.
- **Formato próprio V3D** (ADR-0012): manifesto JSON `.v3d` editável +
  blob binário `.v3db` com validação total (magic/versão/contagens/
  tamanho exato) — round-trip bit-a-bit testado.
- **AssetManager**: cache por caminho relativo ao projeto, reimport por
  mtime, libertação de não-usados, memória aproximada reportável;
  falhas de import nunca derrubam a engine (entrada Failed com erro).
- Marcos anteriores mantidos: fundação (M1), viewport Vulkan com
  swapchain/2 frames in flight (M2) e editor 3D completo (M3).

O que **não existe ainda** ([ROADMAP](docs/ROADMAP.md)): imagens
incorporadas em GLB (uri externo já funciona), importação em disco com
.v3d persistido automaticamente, mips/aniso, luzes dinâmicas, snap,
consola, Android NDK, física/animação/áudio.

## Compilar e executar

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
cd build && ctest --output-on-failure      # 6 suítes, 50 testes
./runtime/vygo-editor                      # O EDITOR 3D
./runtime/vygo-viewport                    # viewport simples
./runtime/vygo-bootstrap --frames 120 --script ../scripts/main.lua
```

Dependências (Lua 5.4.7, volk, Vulkan-Headers, SDL3, Dear ImGui,
nlohmann/json, cgltf, stb_image) vendorizadas — nada a instalar. Sem GPU a engine corre
headless e reporta (`VRT-007`).

Editor: `--project DIR` (cria se ausente) · `--frames N` (CI) ·
`--screenshot f.ppm`. Controlos: Q/W/E/R ferramentas · G local/global ·
Ctrl+Z/Y undo/redo · clique seleciona · arrastar esq orbita · roda zoom.

## Scripting

```lua
function VYGO_Start()
    VYGO.Scene.SetMainCamera("MainCamera")
    spinner = VYGO.Objects.Create("Spinner")
    VYGO.Objects.SetPosition(spinner, 0, 1, 0)
end

function VYGO_Update(deltaTime)
    VYGO.Objects.Rotate(spinner, 0, 90 * deltaTime, 0)
end
```

Sintaxe Lua 5.4 padrão. Contrato completo:
[docs/SCRIPTING_API.md](docs/SCRIPTING_API.md).

## Documentação

- [Arquitetura](docs/ARCHITECTURE.md) · [Arquitetura do editor](docs/EDITOR_ARCHITECTURE.md)
- [Roadmap](docs/ROADMAP.md) · [UI do editor](docs/EDITOR_UI.md)
- [VRenderer — técnica do Vulkan](docs/RENDERER.md)
- [Formato .vscene e projetos](docs/PROJECT_FORMAT.md) · [Testes](docs/TESTING.md)
- [Pipeline de assets](docs/ASSET_PIPELINE.md) · [Formato V3D](docs/V3D_FORMAT.md)
- [API de scripting](docs/SCRIPTING_API.md) · [Dependências](docs/DEPENDENCIES.md) · [Build](docs/BUILD_INSTRUCTIONS.md)
- Decisões: [ADR-0001](docs/DECISIONS/ADR-0001-ids-estaveis.md) ·
  [0002](docs/DECISIONS/ADR-0002-plataforma-sdl3-android.md) ·
  [0003](docs/DECISIONS/ADR-0003-lua-c-api-direta.md) ·
  [0004](docs/DECISIONS/ADR-0004-diagnostico-proprio.md) ·
  [0005](docs/DECISIONS/ADR-0005-sdl3-x11-nomes.md) ·
  [0006](docs/DECISIONS/ADR-0006-pipeline-vulkan-convention.md) ·
  [0007](docs/DECISIONS/ADR-0007-shaders-embutidos.md) ·
  [0008](docs/DECISIONS/ADR-0008-imgui-editor.md) ·
  [0009](docs/DECISIONS/ADR-0009-serializacao-json.md) ·
  [0010](docs/DECISIONS/ADR-0010-editor-core-hooks.md) ·
  [0011](docs/DECISIONS/ADR-0011-importador-cgltf.md) ·
  [0012](docs/DECISIONS/ADR-0012-formato-v3d.md)

## Licença

MIT — ver [LICENSE](LICENSE).
