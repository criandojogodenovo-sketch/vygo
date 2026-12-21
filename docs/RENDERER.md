# VRenderer — Documentação Técnica (Marco 2)

> Estado real do renderer Vulkan. O que existe, como funciona, o que falta.

## Visão geral

```
RendererContext          instância, GPU, device, filas (Marco 1+)
   └── RenderSystem      frame completo: pipelines, buffers, sync, present
         ├── Swapchain   imagens, views, depth, framebuffers, resize
         ├── SceneRenderer  VScene/VObjects → RenderItems (cena → draw)
         ├── GizmoLayer  linhas overlay (gizmos de edição futuros)
         └── Geometry    cubo/grelha/eixos gerados em código
```

## Ciclo de um frame (`RenderSystem::RenderFrame`)

1. Resize pendente? → `Swapchain::Recreate` (fences em idle, destruição
   completa, recriação; pipelines **não** recriados — viewport/scissor
   dinâmicos).
2. `vkWaitForFences` no frame in flight atual (2 frames; índice rotativo).
3. `vkAcquireNextImageKHR` (semáforo imageAvailable; out-of-date →
   recria swapchain e salta o frame).
4. `RecordCommandBuffer`: begin → render pass (clear fundo #12131D +
   depth 1.0) → viewport/scissor → sólidos (pipeline solid, cull back,
   depth RW, push constants model+viewProj) → linhas (pipeline line, sem
   depth) → end.
5. `vkQueueSubmit` (espera imageAvailable no stage color-attachment,
   sinaliza renderFinished + fence).
6. `vkQueuePresentKHR` (espera renderFinished). SUBOPTIMAL → recria no
   próximo frame.

## Pipelines

| | `solid` | `line` |
|---|---|---|
| Topologia | triangle list | line list |
| Cull | back (frontFace **CW** — ver ADR-0006) | none |
| Depth | test + write | sem test (overlay) |
| Push constants | model + viewProj (128 B) | idem |
| Uso | meshes da cena | grelha, eixos, gizmos |

## Formato de vértice (VertexPNC)

`pos(3f) normal(3f) color(3f)` = 36 bytes, binding 0, 3 atributos.
As meshes geradas (`MakeCube/MakeGrid/MakeAxes`) e os futuros GLTF
produzem este layout (GLTF entra pelo mesmo `UploadMesh`).

## Câmara (VCamera + CameraController)

- `CameraController` orbital: yaw/pitch/distância em torno de alvo;
  órbita (arrasto esq), pan (dir/meio/shift+esq), zoom (roda; pinch no
  futuro Android), WASD+QE (movimento do alvo). Pitch limitado a ±89°.
- `ViewMatrix` = LookAt(eye, target, Up mundial).
- `ProjectionMatrix` = `Mat4::Perspective` (Vulkan: Y-flip, depth 0..1) —
  verificado por teste (`camera_projecao_vulkan_valida`).
- O Runtime injeta input da plataforma no controller a cada frame
  (`PumpCameraInput`); códigos de tecla são os lógicos VYGO (VKey),
  definidos no backend SDL3 e estáveis entre plataformas.

## Modo offscreen (testes/CI)

`RenderSystemDesc::offscreen=true`: alvo RGBA8 próprio (TRANSFER_SRC) +
depth; após o frame, cópia para buffer host-visible e `ReadbackPixels()`.
É assim que a CI sem display valida renderização real
(`vygo_test_render_offscreen`: fundo escuro nos cantos, cubo claro no
centro, 5 frames estáveis).

## Sync e lifetime

- 2 frames in flight: fence por frame; semáforos por frame; command pool
  por frame (RESET_COMMAND_BUFFER).
- `Shutdown()` idempotente (handles anulados) — destrutor seguro após
  shutdown explícito (bug de double-free real apanhado e corrigido).
- Ordem de destruição: meshes → frames/sync → offscreen → swapchain →
  pipelines → layout → render pass → surface (surface após tudo o que a
  usa; instância destruída pelo RendererContext dono).

## Estado do swapchain / resize

- `Swapchain::Recreate`: `vkDeviceWaitIdle` → destruição total → criação
  com novas dimensões (clamped às caps da superfície).
- Minimizado (extent 0): criação falha **sem erro** (estado transitório);
  próximo resize repõe.
- Formato: preferência `B8G8R8A8_UNORM` + SRGB_NONLINEAR; presente FIFO
  (vsync) ou MAILBOX (sem vsync, se disponível).

## O que NÃO existe ainda

- Uniform buffers / descriptor sets (materiais dinâmicos, luzes) — Marco 3.
- Texturas e samplers; GLTF; MIPmaps.
- Dynamic rendering (Vulkan 1.3) — render pass clássico em 1.1.
- MSAA; sombras; pipeline de UI (VUI).
- Picking/raycast de gizmos (a camada de desenho existe; interação no
  marco do editor).
- Backend Android (ANativeActivity) — Marco 4; a interface
  `IPlatform`/`ISDL3Surface` já isola o que é preciso.


## Pipeline PBR (Marco 4)

Paralelo ao pipeline clássico (aditivo — zero regressão):

- **`VertexPNU`** (32B): pos+normal+uv — usado por assets importados.
- **Shaders `pbr.vert/frag`** (GLSL→SPIR-V embutidos): Cook-Torrance
  GGX, metallic-roughness; luz direcional fixa; tonemap Reinhard.
- **Materiais**: `GpuMaterial` (fatores + 4 slots de textura) → UBO
  48B (binding 0) + combined image samplers (bindings 1-4) num
  descriptor set por material; `CreateMaterial/UpdateMaterialFactors/
  RebindMaterial/DestroyMaterial`.
- **`TexturePool`**: uploads RGBA8 → staging → image GPU (device-local
  com fallback host-visible); dedupe por nome; samplers partilhados;
  RAII (libertar ANTES do device — ordem no Runtime::Shutdown).
- **`RenderItem`** estendido: `materialId` (>=0 → PBR),
  `submeshBaseIndex/submeshIndexCount` (draws por submesh com material).
- **`RenderFrame(items, viewProj, textures)`**: DrawPbrItems após os
  draws clássicos, mesmo render pass; overlay ImGui no fim.

Degradação: sem pipeline PBR (ex.: dispositivo sem features), assets
não renderizam mas nada crasha (`Renderer/40` warning).
