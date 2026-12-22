# RELATÓRIO TÉCNICO — MARCO 6
## Auditoria e Reconstrução da Experiência Mobile da VYGO Engine

Data: 2026-12-22 · Commit: `8486d00` · Branch: `main`

---

## 1. Sumário

O Marco 6 diagnosticou e corrigiu as causas-raiz da experiência mobile do
editor. Os dois bugs críticos reportados foram resolvidos com correções
arquiteturais (não cosméticas), a UI passou a ser verdadeiramente adaptativa
com fonte nítida por DPI, e os gizmos ganharam tamanho consistente com a
distância, planos de movimento e escala uniforme central. Tudo verificado por
testes automatizados (23/23 no editor; 100% do ctest) e screenshots de
referência validados por regiões em 3 orientações.

**Compatibilidade desktop preservada**: Q/W/E/R mantêm os significados;
botão direito/meio continua pan; roda continua zoom; o layout Desktop é o
clássico com painéis dockados. Nenhuma funcionalidade desktop removida.

---

## 2. Causas-raiz (FASE 1 — auditoria)

| Sintoma reportado | Causa-raiz | Correção |
|---|---|---|
| **Bug 1: tocar num painel mexe a viewport** | `PumpCameraInput` lia `touchX/Y` crus; os eventos FINGER nunca chegam ao ImGui (só o rato sintético); `WantCaptureMouse` não era consultado; pinch usava `static` partilhados entre sessões, nunca limpos | Gate `Runtime::SetCameraInputSuppressed()` decidido pelo hook (que corre ANTES do pump); statics → membros por instância com reset ao levantar os dedos |
| **Bug 2: tocar no cubo fá-lo saltar/afastar** | (a) durante o drag do gizmo a câmara orbitava com o mesmo dedo → o plano de drag recalculava e o objeto saltava; (b) `CursorRay` dividia pontos lógicos (rato/toque) pelos px físicos da swapchain → no Android (~2.6×) o raio apontava ~38% desviado | (a) máquina de estados: o drag ativo suprime a câmara (nunca manipula E orbita); (b) raio calculado no espaço lógico da janela, extraído para função pura `ved::ScreenPointToRay` |
| **UI demasiado pequena em vertical** | Sem fonte TTF (ProggyClean 13px fixos ≈ 5px físicos num telemóvel); `UpdateLayout` decidia por px **físicos** (2400px no telemóvel → layout "Desktop"!) | Fonte LiberationSans embutida (subset 15KB) + `FontScaleDpi=DisplayScale` + `ScaleAllSizes`; layout decidido por pontos **lógicos** |
| **Painéis cortados / fora do ecrã** | Posições fixas (280/300/480px) com `FirstUseEver` — ficavam fora após rotação; popups 420px > largura portrait | Dock por layout com `WorkPos/WorkSize` (safe areas Android); popups clampados à área utilizável |
| **Gizmo "decorativo"?** | Já existia implementação real (auditoria primeiro — regra respeitada); mas o picking usava espaço Local e o desenho Global, e `RayAxisDistance` tinha bug matemático (tc=fração tratada como unidades mundiais) | Picking e desenho na mesma convenção de espaço; FIX da matemática; novos manipuladores |

---

## 3. Fases — o que foi feito

### FASE 2 — Orientações (vertical + horizontal)
- Layout por dimensões lógicas: `Desktop` (≥1100pt) / `MobileLandscape` (principal, conforme pedido) / `MobilePortrait` (separadores Hierarquia/Inspector/Assets; painel ocupa só a parte de baixo — a viewport nunca fica escondida).
- Manifest: `sensorLandscape` → `fullSensor` (portrait passa a ser suportado); `configChanges` mantém a Activity viva na rotação (a SDL reage ao resize da superfície).
- Rotação recalcula viewport/projeção/framebuffer/layout/input (swapchain já reagia ao resize nativo; o layout e o raio agora usam o mesmo espaço lógico).

### FASE 3 — Gizmos 3D reais (corrigidos/estendidos, não duplicados)
- `SizeScaleForDistance`: tamanho mundial proporcional à distância da câmara (clamp 0.3–4.0) → tamanho aparente constante no ecrã.
- Move: eixos XYZ (X vermelho, Y verde, Z azul) + setas nas pontas + **planos de movimento** XY/YZ/ZX (códigos 3–5).
- Rotate: anéis nos 3 eixos com identificação por cor; rotação contínua e previsível (ângulo relativo ao agarre).
- Scale: caixas nas pontas + **escala uniforme central** (código 6, quadrado no centro).
- Hit-testing real por raio-eixo/anel/quadro; responde a rato e toque (`touchScale` 1.8×); atualiza o `VTransform` real do objeto.

### FASE 4 — Interação touch (máquina de estados)
- `Editor::ViewportDown` (toque seleciona — NUNCA transforma), drag só via alça do gizmo, `ViewportUp` termina sem perder a transformação, `CancelManipulation` (Esc) devolve o TRS do início do drag.
- O hook decide a arbitragem ANTES do pump da câmara: input da UI ou drag ativo → câmara suprimida.
- O drag é derivado do estado inicial imutável + raio atual: monotónico, sem saltos, sem regressos (verificado por teste `m6_drag_sem_salto_e_sem_regresso`).

### FASE 5 — Navegação
- `CamNav` (Orbit/Pan/Zoom): o arrasto primário faz o que a ferramenta dita; botão direito/meio continua pan; roda/pinch continua zoom (semântica desktop intacta).
- 2 dedos: pinch=zoom + centro=pan, estado por instância com reset ao levantar.
- `FocusOn` (botão "Foco", tecla F) e `ResetView` (botão "Vista", Home) reais no `CameraController`.

### FASE 6 — Toolbar e atalhos
- Q/W/E/R intactos; +F (foco), Home (vista), Ctrl+Z/Y (undo/redo), G (global/local).
- Setas: nudge do objeto selecionado (0.1; Shift 1.0) — em Select move X/Y; nas ferramentas de transformação X/Z.
- Toolbar compacta em mobile (2 linhas: ferramentas + navegação) com toggles H/I/A/C.

### FASE 7 — Responsividade dos painéis
- Todos dockados pelo layout (nunca fora do ecrã); AddComponent clampado; Assets/Consola reposicionados pelo `Draw()`; separadores em portrait.

---

## 4. Ficheiros alterados (17)

```
android/app/src/main/AndroidManifest.xml        (fullSensor)
engine/VEditor/Include/VEditor/Editor.hpp       (+estados viewport)
engine/VEditor/Include/VEditor/EditorUI.hpp     (3 layouts, NavTool, BindCamera)
engine/VEditor/Include/VEditor/Gizmo.hpp        (+ScreenPointToRay, novos handles)
engine/VEditor/Include/VEditor/vygo_editor_font.h (novo, gerado)
engine/VEditor/Source/Editor.cpp                (ViewportDown/Up/Cancel)
engine/VEditor/Source/EditorUI.cpp              (layouts, toolbar, safe areas)
engine/VEditor/Source/Gizmo.cpp                 (sizeScale, planos, uniforme, FIX)
engine/VObjects/Include/VObjects/CameraController.hpp (+CamNav, FocusOn, ResetView)
engine/VObjects/Source/CameraController.cpp     (modos de navegação)
engine/VRuntime/Include/VRuntime/Runtime.hpp     (+gate, +navmode, pinch por instância)
engine/VRuntime/Source/Runtime.cpp              (PumpCameraInput com arbitragem)
runtime/vygo-editor.cpp                          (CursorRay lógico, hook, DPI/fonte, --win)
scripts/gen_editor_font.py                       (novo)
scripts/m6_screenshots.sh                        (novo)
scripts/m6_validate_shots.py                     (novo)
tests/test_editor.cpp                            (+8 testes M6)
```

---

## 5. Testes (FASE 8)

**Unitários (ctest local, lavapipe): 100% — 8/8 suítes.**
Editor: **23/23** (15 existentes preservados + 8 novos):
- `m6_screen_to_ray_dpi_invariante` — raio idêntico em pt lógicos e px físicos; o bug original (misto px/pt) produz raio diferente;
- `m6_gizmo_tamanho_consistente_com_distancia` — 2× distância ⇒ ~2× tamanho; clamps;
- `m6_gizmo_scale_uniforme_centro` — picking código 6; drag radial ⇒ ×2 uniforme;
- `m6_gizmo_move_plano_aplica_delta` — plano XY aplica (0.7,−0.8), Z intacto;
- `m6_drag_sem_salto_e_sem_regresso` — toque seleciona sem transformar; drag monotónico com posição exata; soltar mantém transformação; Esc devolve TRS do início;
- `m6_camera_nav_modos_e_focus` — Orbit/Pan/Zoom diferenciados; FocusOn/ResetView;
- `m6_layout_por_orientacao` — landscape/portrait/desktop por pontos lógicos;
- `m6_transformacoes_persistem_na_cena` — round-trip save/load de TRS.

**E2E desktop** (xvfb + lavapipe): editor arranca, importa a fixture, renderiza, grava cena, screenshot — 0 erros no diagnóstico.

**Screenshots de referência** (em `download/screenshots/`): `m6-landscape.png` (1280×640), `m6-portrait.png` (640×1280), `m6-desktop.png` (1920×1040) — validados programaticamente por regiões (toolbar VYGO, painéis grafite, viewport com conteúdo real, gizmo) — script `scripts/m6_validate_shots.py`: **0 falhas**.

---

## 6. Build e entrega (FASE 9)

- **Desktop**: Release compilado e 100% testado no sandbox (ctest 8/8).
- **Android arm64-v8a + x86_64**: APK debug compilado **localmente** com o
  toolchain reposto no sandbox (SDK 34, NDK r28b, CMake 3.31.6, JDK 21) e
  validado: launchable-activity `com.vygo.engine.MainActivity`, native-code
  arm64-v8a+x86_64, DT_NEEDED (liblog/libandroid/libvulkan/…), símbolo
  `SDL_main` — entregue como `download/vygo-editor-m6-debug.apk` (16.7MB).
- **Push GitHub**: `main` atualizado (`34e0c36..9a38e6a`, commits `8486d00` +
  `9a38e6a`). A CI (`.github/workflows/android.yml` e `build.yml`) dispara
  automaticamente no push: compila, corre os testes e publica o APK como
  artefacto descarregável — o APK corresponde exatamente ao commit final.
- **Sem validação física no Realme RMX3624** — não acessível a partir do
  sandbox; o comportamento touch/DPI/rotação é verificado por testes
  unitários (23/23) + E2E lavapipe/xvfb + validação por regiões dos
  screenshots.

---

## 7. Limitações (declaração honesta)

1. **Sem validação física no dispositivo** — o RMX3624 não está acessível a partir do sandbox; o comportamento touch/DPI/rotação é verificado por testes unitários + E2E em lavapipe/xvfb + validação por regiões dos screenshots. Os screenshots de referência usam lavapipe (render por software), não o GPU do telemóvel.
2. **Teclado numérico do Inspector em Android**: o backend SDL3 já entrega o texto ao ImGui (teclado virtual via SDLActivity); campos `DragFloat*` exigem o "staged input" do ImGui — funcional, mas a experiência pode ser melhorada num marco futuro com sliders dedicated.
3. **Gestos**: 2 dedos = pinch+pan simultâneos; não há gesto de 2 dedos separado para só-pan (o botão Pan da toolbar cobre o caso).
4. **Drag&drop da hierarquia** (reparenting) funciona com rato; em touch o ImGui 1.92 ainda não sintetiza drag de fonte touch — o reparenting fica disponível pelo menu de contexto (long-press → popup) e botões da toolbar.
5. A fonte embutida é subset ASCII+Latin-1 (o editor é todo PT/ASCII).

---

## 8. Como retomar o roadmap

O Marco 6 não substitui o roadmap: todas as alterações são aditivas (APIs novas: `ScreenPointToRay`, `CamNav`, `SetCameraNavMode`, `SetCameraInputSuppressed`, `ViewportDown/Up/CancelManipulation`, `FocusOn/ResetView`, layouts). O próximo marco pode continuar exatamente de onde o roadmap parou — nenhum significado desktop foi alterado.
