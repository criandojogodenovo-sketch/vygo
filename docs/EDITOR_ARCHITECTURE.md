# Arquitetura do Editor VYGO (Marco 3)

> Como o editor está construído, o que cada peça faz e como interage com a
> engine. Ler junto com [ARCHITECTURE.md](ARCHITECTURE.md).

## Visão geral

```
vygo-editor (app)
 ├── vrt::Runtime           janela + Vulkan + cena + ciclo (Marco 1/2)
 │    └── hooks do editor ──┐
 ├── ved::Editor            CORE: seleção, ferramentas, operações de cena,
 │    └── ved::Gizmo        undo/redo; gizmos move/rotate/scale + picking
 ├── ved::EditorUI          ImGui: toolbar, hierarquia, inspector,
 │                          janela add-component (ADR-0008)
 ├── ved::SceneSerializer   .vscene JSON versionado (ADR-0009)
 └── ved::ProjectManager    project.vygo + diretórios + cenas
```

**Regra central**: a UI não modifica a cena — chama sempre a API do
`Editor` (core), que valida tudo (ciclos, nomes, unicidade) e devolve
`EditorResult`. Isto mantém a lógica testável sem ImGui.

## Ved::Editor (core, sem UI)

Estado (`EditorState`): ferramenta ativa (Select/Move/Rotate/Scale),
espaço (Local/Global), objeto selecionado/hovered, eixo do gizmo em
hover, modo toque.

Operações (todas validadas, todas testadas):
- **Seleção**: `Select(id)` (valida via cena), `PickObject(ray)` —
  raio vs AABB dos objetos com VMeshRenderer ativo; o mais próximo ganha.
- **CRUD**: `CreateObject` (nome único automático "Cubo", "Cubo 1"...),
  `CreateChild`, `DuplicateSelected` (duplica subárvore inteira com
  sufixo " (copy)", IDs novos), `DeleteSelected` (subárvore),
  `RenameSelected` (nome vazio recusado).
- **Reparenting**: `ReparentSelected(newParent)` — delega à cena, que
  deteta ciclos; `kInvalidObjectId` torna o objeto raiz.
- **Undo/Redo**: transformações (pilha de 256 entradas por objeto);
  gizmos gravam o estado pré-drag em `EndDrag`.

## Ved::Gizmo (interação 3D real)

- **Picking**: raio do cursor (construído com a inversa de viewProj da
  câmara orbital) vs manipuladores:
  - Move/Scale: distância mínima raio↔segmento do eixo (`RayAxisDistance`)
    com raio de tolerância (0.14 mundo ≈ 11px; ×1.8 em toque).
  - Rotate: interseção raio↔plano do círculo + anel de tolerância.
- **Drag**: projeta o raio num plano que contém o eixo e é perpendicular
  à vista; o delta ao longo do eixo move (Move) ou escala (Scale).
  Rotate mede o ângulo no plano do círculo e compõe a rotação
  (pré-multiplicação em Global, pós em Local).
- **Desenho**: linhas via `GizmoLayer` do renderer (overlay sem depth) —
  eixos XYZ nas cores canónicas (X vermelho VYGO, Y verde, Z azul),
  destaque âmbar do eixo em hover/arrasto; círculos de 48 segmentos no
  Rotate; pontas com caixa no Scale.
- **Cancelamento**: Esc termina o drag (ver Limitações).

## Ved::EditorUI (ImGui, ADR-0008)

- **Tema VYGO**: grafite/preto (#0E0F13/#16181D) + vermelho #DC1B2A,
  aplicado via `EditorUI_InitTheme()` (estilos + cores ImGui).
- **Toolbar** (topo, sem titlebar): VYGO | cena | ferramentas Q/W/E/R |
  Local/Global (G) | +Objeto | +Filho | Duplicar | Apagar | Undo/Redo |
  toggles de painéis | contagem de objetos.
- **Hierarquia** (esquerda): árvore da cena (raízes → filhos), seleção
  com clique, renomeação com duplo-clique, menu de contexto (criar
  filho/duplicar/renomear/apagar), **drag&drop para reparenting**
  (payload "VYGO_OBJECT"; drop no vazio = tornar raiz).
- **Inspector** (direita): nome+id, VTransform (posição/rotação Euler
  em graus/escala com DragFloat3 e validação de finitos), lista de
  componentes (VMeshRenderer com mesh+ativo, VCamera com FOV/near/far
  + "definir como câmara ativa"), botão "+ Adicionar Componente".
- **Add Component**: janela com pesquisa (case-insensitive por
  nome/categoria), catálogo categorizado (Renderização hoje; Física/
  Áudio/Iluminação/Animação/Gameplay previstas), botões Adicionar com
  unicidade respeitada ("já presente").
- **Layout**: Desktop (painéis ancorados) e Compacto (<1100px —
  painéis flutuantes recolhíveis; base para Android horizontal).

## Runtime hooks (integração sem segunda engine)

O `Runtime` expõe dois hooks usados pelo editor:
1. `SetEditorHook(user, fn)` — chamado por frame após eventos, antes da
   câmara/scripts. O editor: processa gizmos (hover/drag/picking),
   injeta linhas de gizmo na `GizmoLayer`, desenha a UI (NewFrame→Draw→
   Render), e lê atalhos (Q/W/E/R, G, Ctrl+Z/Y, Esc).
2. `SetRawEventHook` (VPlatform/SDL3) — encaminha eventos SDL crus ao
   `ImGui_ImplSDL3_ProcessEvent` antes do processamento da engine;
   eventos consumidos pela UI não chegam à câmara (navegação vs edição
   não conflituam).

O render da UI acontece via **overlay callback** do RenderSystem
(`SetOverlayCallback`): chamado dentro do render pass, após a cena,
antes de EndRenderPass — ImGui desenha com o seu próprio pipeline no
messo render pass (ADR-0008).

## Input e navegação

- **Rato**: clique esq = selecionar/picking; arrastar esq (sem gizmo) =
  orbitar câmara; dir/meio = pan; roda = zoom. Sobre gizmo, o drag do
  gizmo tem prioridade (hover detetado primeiro).
- **Teclado**: Q/W/E/R ferramentas, G alterna Local/Global, Ctrl+Z/Y
  undo/redo, Esc cancela drag, WASD+QE move o alvo da câmara.
- **Toque**: `Editor::SetTouchMode(true)` amplia alvos de picking ×1.8
  (dedos); gesto de um dedo = órbita (futuro: 1 dedo = selecionar quando
  sobre objeto); pinch = zoom (a integrar com o backend Android, Marco 4).

## Ciclo do editor (por frame)

```
Runtime::Run
 ├─ PumpEvents ──(raw hook)──► ImGui_ImplSDL3_ProcessEvent
 ├─ EditorHook (vygo-editor)
 │   ├─ raio do cursor (inversa viewProj)
 │   ├─ gizmo: hover / drag / picking de objetos / atalhos
 │   ├─ linhas de gizmo → GizmoLayer
 │   └─ ImGui: NewFrame → UI.Draw → Render
 ├─ PumpCameraInput (câmara orbital — input não consumido pela UI)
 ├─ Scripts (VYGO_Update)
 ├─ RenderOneFrame (cena + gizmos + overlay ImGui no fim)
 └─ InputState::EndFrame (limpa deltas — bug M2 corrigido)
```

## Prevenção de erros (verificado)

- **Use-after-free/dangling**: seleção guarda `ObjectId` (handle estável
  com geração) — nunca ponteiros; `Find(id)` valida sempre.
- **Ciclos**: reparenting valida na cena (teste dedicado).
- **IDs duplicados**: serializador rejeita ficheiros com IDs repetidos.
- **Escrita parcial**: gravação atómica (`.tmp` + rename POSIX).
- **Componentes destruídos em uso**: Inspector re-consulta por frame
  (`FindComponent`), nunca cacheia ponteiros entre frames.
- **ASan**: 6/6 suítes limpas; única fuga conhecida é interna da libX11
  (ADR-0005).

## Mobile (Marco 5B)

- Mesmo núcleo (Editor/EditorUI) com `SetTouchMode(true)`: gizmos
  1.8x, alvos maiores, snap 0.25.
- Gestos: 1 dedo no viewport = orbitar; 2 dedos = pinch-zoom + pan
  (PumpCameraInput). O ImGui captura primeiro: toques em painéis não
  chegam à câmara.
- Landscape obrigatório (Manifest sensorLandscape); janela 1280x720
  default; UI adapta (max-width %, painéis recolhíveis existentes).
- Projetos: pasta privada por defeito; "Pasta SAF…" (toolbar) para
  escolher árvore externa (persistable URI; DocumentFile).
- Teclado Android para campos numéricos: SDLActivity.showTextInput.
