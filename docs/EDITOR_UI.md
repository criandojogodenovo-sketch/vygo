# UI do Editor VYGO

> Identidade visual, layout e interação. Estado real do Marco 3.

## Identidade

| Elemento | Cor |
|---|---|
| Fundo das janelas | `#16181D` (grafite) |
| Fundo escuro (toolbar/frames) | `#0E0F13` |
| Realce/ação | `#DC1B2A` (vermelho VYGO) |
| Texto | `#E5E6E9` |
| Texto secundário | `#8A8E9A` |
| Eixos do gizmo | X `#E93847` · Y `#4CD964` · Z `#4785F2` |
| Eixo em hover/drag | âmbar `#FFD933` |

Tipografia: default do Dear ImGui (ProggyClean 13px) no Marco 3 —
fonte própria (ex.: Inter/Noto, com glifos PT completos) fica para o
marco de UI dedicado, com atlas por DPI para Android.

## Layout desktop

```
┌──────────────────────────────────────────────────────────────┐
│ VYGO | MainScene  [Selecionar][Mover][Rodar][Escalar]  Global │ 52px
│                    [+Objeto][+Filho][Duplicar][Apagar][↶][↷]  │
├───────────┬──────────────────────────────────────┬────────────┤
│Hierarquia │                                      │ Inspector  │
│ (280px)   │           Viewport 3D                │  (300px)   │
│ ▸ Cubo    │      (cena + gizmos + grid)          │ VTransform │
│ ▾ Filho   │                                      │ pos/rot/esc│
│ ▸ Camera  │                                      │ componentes│
├───────────┴──────────────────────────────────────┴────────────┤
│ (barra inferior: consola — preparada, marco futuro)           │
└──────────────────────────────────────────────────────────────┘
```

- Painéis reposicionáveis (janelas ImGui); posições iniciais fixas
  acima. Toggles na toolbar mostram/ocultam.
- Toolbar: janela fina no topo sem titlebar (largura total).

## Layout compacto (<1100px — base Android horizontal)

- Viewport ocupa o ecrã; hierarquia/inspector como **janelas
  flutuantes recolhíveis** (toggle nos botões da toolbar).
- Toolbar mantém-se numa linha (botões compactos).
- Modo toque (`Editor::SetTouchMode`): alvos de picking ×1.8.
- Sem larguras fixas que cortem em ecrãs pequenos (Realme C33:
  1600×720 — o layout compacto ativa automaticamente).

## Interação

### Rato/teclado (desktop)
| Ação | Resultado |
|---|---|
| Clique (viewport) | Picking do objeto (raycast AABB) |
| Clique (hierarquia) | Seleciona; duplo-clique renomea |
| Arrastar esq. | Órbita da câmara **ou** drag do gizmo (se em hover) |
| Arrastar dir./meio | Pan da câmara |
| Roda | Zoom |
| Q/W/E/R | Select/Move/Rotate/Scale |
| G | Alterna Local/Global |
| Ctrl+Z / Ctrl+Y | Undo / Redo (transformações) |
| Esc | Termina drag do gizmo |
| Drag&drop hierarquia | Reparenting (valida ciclos); no vazio = raiz |
| Menu contexto (right-click) | Criar filho/Duplicar/Renomear/Apagar |

### Toque (preparado, ativa com Marco 4)
- Toque = selecionar; arrastar = órbita (sem gizmo em hover); pinch =
  zoom; alvos de gizmo ampliados (×1.8) para dedos.

### Gizmos (viewport, sobre o objeto selecionado)
- **Move**: 3 setas (eixos); drag move no plano eixo×vista.
- **Rotate**: 3 círculos; drag roda em torno do eixo (ângulo no plano).
- **Scale**: 3 eixos com caixa na ponta; drag escala no eixo.
- Eixo em hover/drag fica âmbar; rotação respeita Local/Global (G).

## O que NÃO existe ainda (honestidade)

- Barra inferior de consola (placeholder no layout; sem conteúdo).
- Ícones (botões textuais; ícones SVG/atlas no marco de UI).
- Docking persistente e multi-viewport (uma janela).
- Fonte própria com DPI scaling para Android.
- Picking tátil multi-dedo (pinch) — integra com backend Android M4.
- Snap de transformações (grid snap/angle snap) — próximo marco.
- Undo/Redo de operações estruturais (criar/apagar/reparent) — só
  transformações têm undo no M3.
