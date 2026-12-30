# ADR-0006 — Pipeline Vulkan: projeção com Y-flip, winding e swapchain

**Estado**: aceite · **Data**: 2026-12-21

## Contexto

Decisões técnicas do primeiro pipeline de renderização (Marco 2) que
fixam convenções para todo o futuro do renderer.

## Decisões

1. **Projeção inverte Y na matriz** (`Mat4::Perspective`: `m[1][1] = -1/tan`).
   Vulkan clip-space tem +Y para baixo; sem o flip a imagem fica invertida.
   Contrapartida obrigatória: **`frontFace = VK_FRONT_FACE_CLOCKWISE`**
   (triângulos CCW em mundo aparecem CW após o flip — sem isto, o cull
   back-face esvazia o cubo, bug real apanhado no desenvolvimento).
2. **Depth 0..1** (standard Vulkan, `depthCompareOp = LESS`).
3. **Extensões**: `VK_KHR_swapchain` ativada no dispositivo lógico com
   verificação prévia (sem ela, o volk deixa `vkCreateSwapchainKHR` a NULL
   e a chamada é segfault — bug real apanhado).
4. **Frames in flight = 2** com fences por frame + semáforos
   image-available/render-finished; `vkWaitForFences` antes de reutilizar.
5. **Push constants (128 B = model + viewProj)** em vez de uniform buffers
   no Marco 2: zero alocações por frame; UBOs entram quando houver
   materiais com dados por objeto (Marco 3).
6. **Pipelines**: `solid` (triangle list, cull back, depth RW) e `line`
   (line list, sem depth — overlay de grelha/eixos/gizmos). Viewport e
   scissor dinâmicos (resize sem recriar pipelines).
7. **Modo offscreen** (sem janela) no RenderSystem: mesmo render pass e
   pipelines, alvo RGBA8 + readback host. É o que permite testes de
   renderização e screenshots em CI sem display.

## Consequências

+ Convenções fixadas e testadas (`camera_projecao_vulkan_valida`).
+ Swapchain recriável (resize) sem recriar pipelines/buffers.
- Sem dynamic rendering (Vulkan 1.1 base): render pass clássico — troca
  para `VK_KHR_dynamic_rendering` quando exigirmos 1.3.
