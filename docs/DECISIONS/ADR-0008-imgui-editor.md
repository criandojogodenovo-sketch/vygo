# ADR-0008 — Dear ImGui para a UI do editor

**Estado**: aceite · **Data**: 2026-12-21

## Contexto

O Marco 3 exige um editor 3D completo (hierarquia, inspector, toolbar,
gizmos interativos) para desktop e, no futuro, Android horizontal.
Decisão: biblioteca de UI ou UI própria?

## Decisão

**Dear ImGui 1.92.5** (vendorizada, MIT) com backends SDL3 + Vulkan,
integrada por overlay no render pass existente do RenderSystem.

## Análise das alternativas

| Critério | Dear ImGui | UI própria | Qt/Flutter | Nuklear |
|---|---|---|---|---|
| Peso | ~1.5MB fonte, sem deps | 0 (mas custo dev enorme) | 100MB+ runtime | ~500KB |
| Vulkan | backend oficial | a construir | não (OpenGL/RHI próprio) | sim (manual) |
| Android/tátil | suporte touch + scaling | a construir | sim | parcial |
| Tempo até funcional | dias | meses | semanas (integração hostil) | semanas |
| Manutenção | comunidade enorme | só nós | pesada | pequena |
| Customização visual | temas completos (aplicado: grafite/vermelho VYGO) | total | parcial | parcial |

**Contra-argumentos pesados contra ImGui**: modo retido seria melhor
para mobile; DPI/ATLAS por densidade exige cuidado no Android; look
"de ferramenta" sem theming (mitigado com o tema VYGO próprio).

**A favor**: é o padrão de facto em engines (Godot usou até 4.x para
tools, Filament Studio, muitos editores); backends SDL3+Vulkan oficiais
eliminam código de integração; o editor desktop é o caso de uso
perfeito de modo imediato. Para o **jogo em runtime** a VYGO terá VUI
própria (modo retido) — ImGui fica **apenas no editor**, compilável
fora do build de jogo (`VYGO_BUILD_EDITOR=OFF`).

## Integração (decisões técnicas)

1. **Overlay no render pass do RenderSystem** (`SetOverlayCallback`):
   a UI desenha dentro do render pass da cena, no fim — sem segundo
   renderer, sem segunda swapchain (requisito do marco).
2. **Eventos**: hook cru na VPlatform (`SetRawEventHook`) encaminha
   SDL events ao `ImGui_ImplSDL3_ProcessEvent`; eventos consumidos
   pela UI não chegam à câmara (navegação vs edição).
3. **volk**: backend ImGui compilado com `IMGUI_IMPL_VULKAN_USE_VOLK`
   para usar os function pointers já carregados pela engine (bug real
   corrigido: sem isto, ponteiros NULL => segfault).
4. **Ciclo**: hook do Runtime (`SetEditorHook`) corre NewFrame→Draw→
   Render antes do RenderFrame da cena.

## Consequências

+ Editor funcional em dias, testável (lógica no `Editor` core sem UI).
+ Tema VYGO aplicado (grafite/vermelho) — identidade mantida.
- Runtime de jogo nunca linka ImGui (build flag) — sem peso em Android.
- Fonte/DPI próprio para Android fica para o marco de UI (documentado).
