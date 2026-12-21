# VYGO Engine

Engine 3D multiplataforma em C++20 com renderização Vulkan e scripting
Lua 5.4. Em desenvolvimento ativo — **Marco 2 (viewport 3D) concluído**.

| | |
|---|---|
| Linguagem do núcleo | C++20 |
| Gráficos | Vulkan 1.1 (único backend; sem OpenGL) |
| Janela/Input | SDL3 (desktop) · ANativeActivity (Android, marco 4) |
| Scripting | Lua 5.4 com API própria `VYGO.*` |
| Build | CMake ≥ 3.24 |
| Plataformas alvo | Android (NDK), Windows, Linux |

## Estado real (Marco 2)

O que **funciona hoje**, validado com GPU real (CI) e ICD de software
lavapipe/llvmpipe localmente + testes automatizados:

- **VPlatform + SDL3** — janela real, eventos, input (teclado/rato com
  códigos lógicos próprios), resize, ciclo de vida, criação de
  `VkSurfaceKHR` (todo o SDL confinado à VPlatform — ADR-0005).
- **VRenderer completo** — swapchain (FIFO/MAILBOX, resize/recriação),
  depth buffer (D32→D24 fallback), render pass, **2 pipelines** (sólido
  iluminado + linhas overlay), vertex/index buffers, push constants,
  **2 frames in flight** com fences/semáforos, apresentação validada.
- **Geometria 3D real** — cubo (24 vértices, normais por face, índices),
  grelha 10×10, eixos XYZ coloridos; shaders GLSL→SPIR-V embutidos
  (ADR-0007) com iluminação lambert + rim.
- **Câmara orbital** — órbita/pan/zoom (roda)/WASD+QE, pitch limitado,
  projeção Vulkan correta (Y-flip + depth 0..1 — testada).
- **Integração cena→render** — `SceneRenderer` percorre VObjects
  (VTransform/VMeshRenderer) e emite draw calls; grelha/eixos/gizmos são
  linhas overlay sem depth. **GizmoLayer** pronta para os gizmos do editor.
- **Modo offscreen** — mesmo pipeline sem janela + readback de pixels:
  é assim que a CI valida renderização real sem display.
- **Apps**: `vygo-viewport` (janela + câmara interativa) e
  `vygo-bootstrap` (headless + Lua).

Marco 1 (fundação: VCore, VDiagnostics, IDs estáveis, Lua 5.4 + API VYGO,
cena com hierarquia, 23 testes) — tudo mantido e re-testado.

O que **não existe ainda** ([ROADMAP](docs/ROADMAP.md)): materiais UBOs,
texturas, GLTF (Marco 3), Android NDK (Marco 4), física, animação, áudio,
editor.

## Compilar e executar

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
cd build && ctest --output-on-failure      # 4 suites, 29 testes
./runtime/vygo-viewport                    # janela + cubo + grelha + câmara
./runtime/vygo-bootstrap --frames 120 --script ../scripts/main.lua
```

Dependências (Lua 5.4.7, volk, Vulkan-Headers, SDL3) vendorizadas — nada
a instalar. Sem GPU a engine corre headless e reporta (`VRT-007`).
Detalhes em [docs/BUILD_INSTRUCTIONS.md](docs/BUILD_INSTRUCTIONS.md).

Controlos do viewport: arrastar esq = orbitar · dir/meio = pan · roda =
zoom · WASD+QE = mover alvo.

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

Sintaxe Lua 5.4 padrão, sem modificações. Contrato completo da API:
[docs/SCRIPTING_API.md](docs/SCRIPTING_API.md).

## Documentação

- [Arquitetura](docs/ARCHITECTURE.md)
- [Roadmap](docs/ROADMAP.md)
- [VRenderer — técnica do Vulkan](docs/RENDERER.md)
- [API de scripting](docs/SCRIPTING_API.md)
- [Dependências e justificações](docs/DEPENDENCIES.md)
- [Instruções de build](docs/BUILD_INSTRUCTIONS.md)
- Decisões de arquitetura: [ADR-0001](docs/DECISIONS/ADR-0001-ids-estaveis.md) ·
  [ADR-0002](docs/DECISIONS/ADR-0002-plataforma-sdl3-android.md) ·
  [ADR-0003](docs/DECISIONS/ADR-0003-lua-c-api-direta.md) ·
  [ADR-0004](docs/DECISIONS/ADR-0004-diagnostico-proprio.md) ·
  [ADR-0005](docs/DECISIONS/ADR-0005-sdl3-x11-nomes.md) ·
  [ADR-0006](docs/DECISIONS/ADR-0006-pipeline-vulkan-convention.md) ·
  [ADR-0007](docs/DECISIONS/ADR-0007-shaders-embutidos.md)

## Licença

MIT — ver [LICENSE](LICENSE).
