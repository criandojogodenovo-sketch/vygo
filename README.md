# VYGO Engine

Engine 3D multiplataforma em C++20 com renderização Vulkan e scripting
Lua 5.4. Em desenvolvimento ativo — **Marco 1 (fundação) concluído**.

| | |
|---|---|
| Linguagem do núcleo | C++20 |
| Gráficos | Vulkan (único backend; sem OpenGL) |
| Scripting | Lua 5.4 com API própria `VYGO.*` |
| Build | CMake ≥ 3.24 |
| Plataformas alvo | Android (NDK), Windows, Linux |

## Estado real (Marco 1)

O que **funciona hoje** (testado, com testes automatizados):

- **VCore** — tipos, IDs estáveis (índice+geração, ADR-0001), pool de
  objetos, relógio com delta limitado, barramento de eventos, matemática
  (Vec3/Quat/Mat4 column-major Vulkan).
- **VDiagnostics** — sistema de diagnóstico próprio: 5 severidades, 15
  módulos, códigos `VXX-NNN`, contexto de código, sinks consola+ring buffer.
- **VPlatform** — abstração completa + backend headless (ciclo de vida,
  input, quit).
- **VRenderer** — inicialização Vulkan real via volk: instância, camadas de
  validação quando disponíveis, seleção pontuada de GPU, dispositivo lógico,
  fila gráfica. Sem GPU reporta honestamente (`VRT-007`) e a engine continua.
- **VScene/VObjects** — hierarquia com detecção de ciclos, destruição de
  subárvore, câmara ativa, componentes (VTransform/VCamera/VMeshRenderer).
- **VScript** — Lua 5.4 + API `VYGO.Objects/Scene/Diagnostics/Time`,
  circuit breaker (script com 3 erros desliga sem derrubar a engine).
- **VRuntime** — orquestração e `vygo-bootstrap`, executável de arranque.

O que **não existe ainda** (ver [ROADMAP](docs/ROADMAP.md)): janela/
swapchain (Marco 2), renderização de geometria, física, animação, áudio,
assets, editor, build Android.

## Compilar e executar

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
cd build && ctest --output-on-failure      # 20 testes
./runtime/vygo-bootstrap --frames 120 --script ../scripts/main.lua
```

Dependências (Lua 5.4.7, volk, Vulkan-Headers) vendorizadas — nada a
instalar. Detalhes em [docs/BUILD_INSTRUCTIONS.md](docs/BUILD_INSTRUCTIONS.md).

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
- [API de scripting](docs/SCRIPTING_API.md)
- [Dependências e justificações](docs/DEPENDENCIES.md)
- [Instruções de build](docs/BUILD_INSTRUCTIONS.md)
- Decisões de arquitetura: [ADR-0001](docs/DECISIONS/ADR-0001-ids-estaveis.md) ·
  [ADR-0002](docs/DECISIONS/ADR-0002-plataforma-sdl3-android.md) ·
  [ADR-0003](docs/DECISIONS/ADR-0003-lua-c-api-direta.md) ·
  [ADR-0004](docs/DECISIONS/ADR-0004-diagnostico-proprio.md)

## Licença

MIT — ver [LICENSE](LICENSE).
