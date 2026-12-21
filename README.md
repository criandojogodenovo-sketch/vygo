# VYGO Engine

Engine 3D multiplataforma em C++20 com renderização Vulkan, editor 3D
próprio e scripting Lua 5.4. Em desenvolvimento ativo — **Marco 3
(núcleo do editor 3D) concluído**.

| | |
|---|---|
| Linguagem do núcleo | C++20 |
| Gráficos | Vulkan 1.1 (único backend; sem OpenGL) |
| Janela/Input | SDL3 (desktop) · ANativeActivity (Android, marco 5) |
| Editor | VYGO Editor 3D (ImGui com tema próprio) |
| Scripting | Lua 5.4 com API própria `VYGO.*` |
| Build | CMake ≥ 3.24 |
| Plataformas alvo | Android (NDK), Windows, Linux |

## Estado real (Marco 3 — Editor 3D)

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
- Marcos anteriores mantidos: fundação completa (M1) e viewport Vulkan
  com swapchain/2 frames in flight/câmara orbital (M2).

O que **não existe ainda** ([ROADMAP](docs/ROADMAP.md)): undo
estrutural (criar/apagar), snap, consola do editor, UBOs/materiais,
texturas, GLTF, Android NDK, física/animação/áudio.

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
nlohmann/json) vendorizadas — nada a instalar. Sem GPU a engine corre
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
  [0010](docs/DECISIONS/ADR-0010-editor-core-hooks.md)

## Licença

MIT — ver [LICENSE](LICENSE).
