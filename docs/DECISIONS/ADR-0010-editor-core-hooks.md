# ADR-0010 — Editor: lógica core sem UI + hooks no Runtime

**Estado**: aceite · **Data**: 2026-12-21

## Contexto

O editor precisa de manipular a cena (seleção, CRUD, gizmos) E ter UI.
Uma UI que manipula a cena diretamente seria untestável e duplicaria
validação. Além disso, o editor não pode ser um segundo runtime: a
arquitetura pede zero sistemas paralelos.

## Decisão

1. **`ved::Editor` é o core sem UI** (sem um único include de ImGui):
   seleção, ferramentas, operações de cena (delegam na `SceneManager`
   que valida ciclos), gizmos (picking/drag matemático), undo/redo.
   **Toda a lógica é testável em unit tests** (suite `editor`: 11).
2. **`ved::EditorUI` é só desenho**: cada botão/campo chama a API do
   core; nunca toca na cena diretamente.
3. **Integração por hooks, não por fork do ciclo**:
   - `Runtime::SetEditorHook(fn)` — chamado por frame no ponto certo
     (após eventos, antes da câmara/scripts/render);
   - `IPlatform::SetRawEventHook` — eventos crus (ImGui) antes do
     processamento da engine (permite "consumir" eventos da UI);
   - `RenderSystem::SetOverlayCallback` — UI desenhada dentro do
     render pass da cena (sem 2º renderer/swapchain).
4. **Correções na fundação para suportar o editor** (gaps do M2):
   - `InputState::EndFrame()` agora chamado no fim do ciclo (deltas de
     rato acumulavam para sempre — bug real);
   - `Mat4::Inverse` (picking: raio do cursor), `Quat::ToEulerDegrees`
     (inspector), `Quat::Conjugated`;
   - `SceneManager::SetParent(id, kInvalidObjectId)` = tornar raiz;
   - `SceneManager::SetName` (load preserva o nome da cena);
   - `IPlatform::MutableInput` (EndFrame pelo Runtime).

## Consequências

+ O jogo runtime (`vygo-bootstrap`) não linka editor nem ImGui
  (`VYGO_BUILD_EDITOR=OFF` produz engine sem UI).
+ Testes de editor correm sem janela, sem Vulkan, sem ImGui — rápidos.
+ Novas features do editor entram no core (com testes) e a UI só as
  expõe.
- Dois hooks a manter documentados (EDITOR_ARCHITECTURE.md cobre).
