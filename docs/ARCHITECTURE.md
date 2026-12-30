# Arquitetura da VYGO Engine

> Versão 0.1.0 — Marco 1 (fundação). Este documento descreve **o que existe hoje**
> e o que está planeado; nada aqui declara funcionalidade não implementada.

## Visão geral

A VYGO é uma engine 3D exclusivamente gráfica (sem 2D), multiplataforma
(Android, Windows, Linux), com núcleo C++20, renderização Vulkan e lógica de
jogo em Lua 5.4. A arquitetura é modular com fronteiras claras entre
subsystems, mas sem fragmentação: os módulos vivem no mesmo alvo de build
(`vygo_engine`) e comunicam por interfaces explícitas.

```
┌─────────────────────────────────────────────────────────┐
│                    Aplicações                            │
│   vygo-bootstrap (runtime)   editor (futuro)            │
├─────────────────────────────────────────────────────────┤
│  VRuntime — orquestração, ciclo principal, estado        │
├──────────┬──────────┬──────────┬───────────┬────────────┤
│ VPlatform│ VRenderer│ VScene   │ VScript   │ VDiagnostics│
│ (janela/ │ (Vulkan) │ (world)  │ (Lua 5.4)│ (diagnóstico)│
│  input)  │          │          │           │             │
├──────────┴──────────┴──────────┴───────────┴────────────┤
│  VCore — tipos, IDs estáveis, tempo, eventos, matemática │
│  VObjects — VObject, VComponent, VTransform, VCamera...  │
├─────────────────────────────────────────────────────────┤
│  third_party: Lua 5.4 (MIT) · volk (MIT) · Vulkan-Headers│
└─────────────────────────────────────────────────────────┘
```

## Módulos e responsabilidades

### VCore (`vygo::vc`)
Fundação partilhada por tudo:
- **Tipos base** (`Fundamental.hpp`): aliases `i8..u64/f32/f64/usize/isize` no
  namespace raiz `vygo`, `ObjectId` (handle estável de 8 bytes: índice+geração).
- **ObjectPool** (`ObjectPool.hpp`): pool genérico com slots indexados e
  geração incremental. Handles reciclados ficam invalidados — a base dos
  IDs estáveis de objetos.
- **Clock** (`Time.hpp`): relógio monotónico com fonte substituível
  (`ITimeSource`) para testes determinísticos; delta limitado por omissão
  a 100 ms.
- **EventBus** (`EventBus.cpp`): barramento single-thread, subscrições por
  token cancelável.
- **Math** (`Math.hpp`): `Vec2/3/4`, `Quat`, `Mat4` column-major (Vulkan:
  profundidade 0..1, Y invertida na projeção), `LookAt`, `Perspective`,
  composição TRS.

### VDiagnostics (`vygo::vd`)
Sistema de diagnóstico próprio — deliberadamente **não** é um log genérico:
- Severidades: Trace / Info / Warning / Error / Critical.
- Módulos de origem: 15 módulos com prefixos (VCO, VPL, VRE, VSC, VOB, VSR,
  VAU, VAS, VAN, VEN, VUI, VED, VRT, VDI, VGM).
- Códigos `VXX-NNN` (ex.: `VRE-012`) com macro `VYGO_DIAG_CODE`.
- Contexto: ficheiro/linha/função + campo `detail` livre (nome do asset, etc.).
- Sinks: `ConsoleSink` (cores ANSI opcionais) e `RingBufferSink` (2048
  registos; alimenta o futuro editor e os testes).
- `DiagnosticsHub` com contadores por severidade e `Stamp(tempo, frame)` para
  carimbar registos com o momento exato da ocorrência.

### VPlatform (`vygo::vp`)
Abstração de plataforma com dois backends (Marco 2):
- `IPlatform`: `Initialize/PumpEvents/Shutdown`, `Lifecycle()` (Running/
  Paused/Stopped/Terminated — alinhado com o ciclo Android), `Input()`,
  `NativeWindow()`, `TimeNow()`.
- `InputState`: teclado (256 códigos lógicos), rato (3 botões + deltas +
  roda), transições "pressed" limpas por frame.
- **Backend SDL3** (Marco 2): janela, eventos, resize, input com mapa de
  teclas próprio (VKey), criação de `VkSurfaceKHR` via `ISDL3Surface`
  (ADR-0005). Todo o SDL confinado a `PlatformSDL3.cpp`.
- **Backend Headless**: CI/testes/servidor.
- Android (ANativeActivity) planeado no Marco 4; a interface já cobre o
  necessário (lifecycle + surface).

### VRenderer (`vygo::vr`)
Inicialização Vulkan progressiva e honesta (estados explícitos):
`Uninitialized → LoaderReady → InstanceReady → DeviceReady → SurfaceReady`.
- Loader via **volk** (dlopen do `libvulkan.so.1` / `vulkan-1.dll`).
- Instância com camadas de validação **se disponíveis** (sem falhar sem elas)
  e `VK_EXT_debug_utils` com callback para o VDiagnostics; extensões de
  superfície pedidas pela plataforma são validadas e juntadas.
- Enumeração e pontuação de dispositivos físicos (discreta > integrada;
  memória local como desempate); família de fila gráfica obrigatória.
- Dispositivo lógico + filas (gráfica + apresentação) com `VK_KHR_swapchain`
  verificada; `volkLoadDevice` para os entrypoints.
- `InitTrace` expõe exatamente o que aconteceu (extensões, camadas,
  dispositivos, notas) — sem fingir GPU onde não há.
- **Marco 2 — RenderSystem**: swapchain completa (formato/caps/modos,
  FIFO/MAILBOX, depth D32→D24, framebuffers, recriação em resize), render
  pass, 2 pipelines (sólido + linhas, ADR-0006), vertex/index buffers,
  push constants (model+viewProj), **2 frames in flight** com
  fences/semáforos, apresentação; **modo offscreen** com readback para
  testes/screenshot sem display. Detalhe técnico completo em
  [RENDERER.md](RENDERER.md).
- **SceneRenderer**: ponte cena→render — percorre VObjects
  (VTransform/VMeshRenderer) e emite `RenderItem`s; grelha/eixos/gizmos
  são linhas overlay (sem depth). GizmoLayer pronta para os gizmos do
  editor (Marco 6+).

### VScene (`vygo::vs`) e VObjects (`vygo::vo`)
- `SceneManager`: criação/destruição (subárvore completa), `Find` por handle
  estável, `FindByName`, reparenting com **deteção de ciclos**, câmara ativa
  (uma por cena), travessia pré-ordem.
- `VObject`: agregação de componentes (um por tipo no marco 1), nome,
  hierarquia pai/filhos, `WorldMatrix()` composta desde a raiz.
- Componentes: `VTransform` (TRS), `VCamera` (FOV/near/far/ativa),
  `VMeshRenderer` (referência lógica a mesh/material por nome).

### VPhysics (`vygo::vph`) — FASE 4
Núcleo de física partilhado (Android/Windows/Linux) sobre o **Jolt
Physics 5.3** (MIT, vendored em `third_party/jolt`; ver
[FASE4_FISICA_PLAY.md](FASE4_FISICA_PLAY.md)):
- `PhysicsWorld`: wrapper com pimpl (um único TU inclui Jolt), passo
  FIXO 1/60 + acumulador com clamp, gravidade global e por corpo,
  corpos estático/rígido/cinemático, formas caixa/esfera/cápsula/
  plano/malha (estática), triggers com eventos entrar/sair, dormentes.
- Componentes de cena: `VBody` (tipo/massa/atrito/ressalto/gravidade) e
  `VCollider` (forma/tamanho/offset/rotação/trigger) — serializados em
  `.vscene`.
- `ved::PlayMode` (VEditor): Modo Play partilhado — fotografia da cena,
  simulação, Pausa, e Parar que **repõe a cena exacta sem marcar
  alterações**; câmara da cena no render; triggers no terminal.

### VScript (`vygo::vscript`)
Runtime Lua 5.4 com API própria (ADR-0003 — integração via Lua C API direta):
- Ciclo de vida: `VYGO_Start` → `VYGO_Update(dt)` → `VYGO_OnDestroy`
  (funções globais opcionais; scripts podem definir só as que precisam).
- API `VYGO.*` em quatro módulos: `VYGO.Objects`, `VYGO.Scene`,
  `VYGO.Diagnostics`, `VYGO.Time` (contrato completo em
  `docs/SCRIPTING_API.md`).
- Tratamento de erros em três camadas: erro de sintaxe rejeita o chunk;
  erro de runtime reporta `VSR-100` e incrementa contador; **circuit
  breaker** desativa o script após 3 erros sem o derrubar a engine.
- IDs de objetos trocados com Lua como inteiros packed (u64) — nunca
  ponteiros.

### VRuntime (`vygo::vrt`)
Orquestrador: inicializa subsistemas por ordem (diagnóstico → plataforma →
renderer → cena → scripts), executa o ciclo principal (eventos → ciclo de
vida → tempo → scripts → render → input), encerra na ordem inversa.
`StatusReport()` imprime o estado real de cada subsistema. Falha de Vulkan
**não** impede o arranque (jogo sem renderização); falha de plataforma sim.

## Fluxo de um frame

1. `StampDiagnostics` — carimba tempo/frame nos próximos registos.
2. `PumpEvents` — SO: janela/input/pedido de quit/resize.
3. Lifecycle — Android `Paused/Stopped` suspende a simulação.
4. `Clock::Tick` — delta limitado.
5. `PumpCameraInput` + `CameraController::Update` — órbita/pan/zoom/WASD.
6. `ScriptRuntime::UpdateAll(dt)` — `VYGO_Update` em scripts ativos.
7. `RenderOneFrame` — `SceneRenderer::CollectFrame` (VObjects→itens) +
   `RenderSystem::RenderFrame` (record + submit + present; resize
   detetado → swapchain recriada).
8. `InputState::EndFrame` — limpa transições.

## Regras de qualidade

- **RAII** em todos os recursos Vulkan (destruição na ordem inversa;
  `vkDeviceWaitIdle` antes de destruir; shutdown idempotente).
- **Ownership**: `unique_ptr` para subsistemas do Runtime; move-only nos
  contextos; `VYGO_NON_COPYABLE` onde copiar não faz sentido.
- **IDs estáveis**: todo o acesso a objetos passa por `ObjectId` validado
  (geração); nenhum ponteiro cru atravessa a fronteira C++/Lua.
- **Sync GPU/CPU**: 2 frames in flight; fences por frame; semáforos
  acquire/present; nada é destruído sem `vkDeviceWaitIdle`.
- **Degradação controlada**: script/asset/renderer falham → diagnóstico +
  continuação; plataforma falha → encerramento.
- **Testes**: 4 suítes CTest (core, cena+Lua, renderer, render offscreen
  com validação de pixels), com ASan+UBSan no build de desenvolvimento.

## O que NÃO existe ainda (honestidade da documentação)

- Materiais UBOs/descriptor sets, texturas, meshes externas/GLTF (Marco 3).
- Animação, partículas, VUI. (Física e Modo Play existem desde a FASE 4
  — ver VPhysics acima; áudio tem pré-audição via VAssets.)
- Sandboxing por script (ambientes Lua isolados) — planeado no Marco 3.
- Build Android (NDK + ANativeActivity) — Marco 4; não declarado funcional.
- Interação de gizmos (picking/drag) — a camada de desenho existe; a
  interação chega com o editor (Marco 6+).

## Android (Marco 5B)

Camadas por plataforma:
- `VPlatform`: backend SDL3 (a SDL3 em Android envolve ANativeActivity;
  cria VkSurfaceKHR via vkCreateAndroidSurfaceKHR a partir do
  ANativeWindow). InputState ganhou touch multi-dedo (dedo 0 = botão
  esq. do rato). AndroidBridge expõe ciclo de vida + JNI
  (FilesDir/SAF); stubs desktop transparentes.
- `VRenderer`: Vulkan inalterado (o mesmo código compila em Android;
  device físico via volk dlopen — NUNCA presumir caps: o RenderSystem
  já valida extensões/limites).
- `VRuntime`: PumpCameraInput interpreta gestos (1 dedo orbit;
  2 dedos pinch+pan).
- Runtime do editor: UM corpo (VygoEditorRun) partilhado desktop/
  Android; em Android `add_library SHARED` + SDL_main exportado
  (SDL_main.h) chamado pela SDLActivity (Java) via JNI.

Regras: nunca chamar Vulkan fora da main thread; surface pode ser
destruída em pausa (o SDL reporta; a swapchain recria por dims).
Sem permissões de storage: pasta privada (getExternalFilesDir) para
projetos; SAF para guardar/abrir onde o utilizador escolher.
