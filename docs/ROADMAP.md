# Roadmap da VYGO Engine

Cada marco só é declarado concluído quando: compila, passa os testes e corre
no ambiente aplicável. Nada é declarado antecipadamente.

## Marco 1 — Fundação (CONCLUÍDO 2026-12-20)

- [x] VCore: tipos, ObjectId estável (índice+geração), ObjectPool, Clock,
      EventBus, matemática (Vec3/Quat/Mat4).
- [x] VDiagnostics: severidades, 15 módulos, códigos VXX-NNN, contexto,
      ConsoleSink + RingBufferSink, contadores.
- [x] VPlatform: interface completa + backend Headless (ciclo de vida,
      input, quit).
- [x] VRenderer: Vulkan via volk — instância, validação opcional, seleção
      pontuada de GPU, dispositivo lógico, fila gráfica; degradação honesta.
- [x] VScene/VObjects: hierarquia, destruição de subárvore, reparenting com
      deteção de ciclos, câmara ativa, componentes (Transform/Camera/
      MeshRenderer).
- [x] VScript: Lua 5.4, API `VYGO.Objects/Scene/Diagnostics/Time`,
      circuit breaker de erros.
- [x] VRuntime + `vygo-bootstrap` executável; 20 testes em CTest
      (9 core + 11 integração) a passar com ASan+UBSan.

## Marco 2 — Janela e primeiro triângulo

- [ ] Backend SDL3 da VPlatform (Windows/Linux; avaliar no ADR-0002 se
      mantém para Android ou se usa ANativeActivity direto).
- [ ] `VkSurfaceKHR` + swapchain (3 imagens, FIFO).
- [ ] Render pass + pipeline gráfico mínimo (shader SPIR-V versionado em
      `assets/shaders/`).
- [ ] Geometria hardcoded (triângulo colorido) — **não** apresentada como
      "cubo" enquanto for triângulo.
- [ ] Câmara funcional (view+proj reais da VCamera ativa).
- [ ] CI GitHub Actions com ICD lavapipe para validar Vulkan ponta a ponta.

## Marco 3 — Assets e cena persistente

- [ ] VAssets: carregamento de `.vscene` (JSON legível) + cache.
- [ ] Formato `.v3d` v1: header de metadados + blob binário (posições,
      normais, índices).
- [ ] Meshes reais no VMeshRenderer; primeiro cubo de verdade.
- [ ] Sandboxing de scripts (ambiente por script) + `VYGO.Input.*`.

## Marco 4 — Android

- [ ] Toolchain NDK no CMake (presets); backend ANativeActivity.
- [ ] Ciclo de vida Android real (Paused/Stopped testados).
- [ ] Storage Access Framework para pasta de projetos (sem permissões
      irrestritas), cache privada, escrita atómica.
- [ ] APK de demonstração.

## Marco 5 — Física e gameplay

- [ ] VPhysics: corpos estáticos/dinâmicos, gravidade, colisores.
- [ ] `VYGO.Physics.*` + eventos `VYGO_OnCollision` reais.

## Marco 6+ (ordenar à medida da necessidade)

- VAnimation (timeline/tracks/keyframes/esquelética).
- VAudio (fontes, espacial, efeitos).
- Partículas; iluminação/sombras/HDRI/skybox/fog.
- VUI (biblioteca de interface própria) + editor (desktop e Android,
  tema escuro com detalhes vermelhos).
- Importação GLTF/GLB; formatos `.vygo/.vscene/.vmat/.vscript/.vanim/.vui/.vfx`.
- Exportação APK a partir do editor.
