# AUDITORIA DO EDITOR ANDROID — MARCO 9

Data: 2026-12-23 · Base: `59ae51e` (branch `main`, sync com origin)
Método: leitura integral dos ficheiros citados, antes de qualquer alteração.
Regra respeitada: nenhum código foi modificado antes desta auditoria.

---

## A1 — Orientação horizontal

**Problema 1 (crítico): a app NÃO permanece em landscape.**
- `MainActivity.java:36-41` — `onResume()` chama
  `setRequestedOrientation(SCREEN_ORIENTATION_FULL_SENSOR)`. Isto acontece
  ao **regressar do seletor SAF**, ao **retomar do background**, ao
  **regressar de outra Activity** — exatamente os cenários proibidos.
  Se o telemóvel estiver deitado em portrait, a app volta a portrait.
- `AndroidManifest.xml:28,41` — `android:screenOrientation="fullSensor"`
  em AMBAS as activities (também `org.libsdl.app.SDLActivity`), permitindo
  portrait.
- `onCreate` (L32) pede `SENSOR_LANDSCAPE`, mas o `onResume` sobrepõe-se
  logo de seguida (a Activity faz onResume imediatamente após onCreate).

**Correto no código atual:** `configChanges` cobre rotação sem recriar
(L29); `singleTask` + `launchMode` ok; janela SDL reagindo ao resize
(`SDL_EVENT_WINDOW_RESIZED` em PlatformSDL3.cpp:262).

**Conflito identificado:** `SENSOR_LANDSCAPE` (onCreate) vs
`FULL_SENSOR` (onResume) vs `fullSensor` (manifest). Três valores
diferentes; nenhum garante landscape persistente.

**Correção planeada:** `SENSOR_LANDSCAPE` no manifest (ambas as
activities) + onCreate; remover o `FULL_SENSOR` do onResume; nunca
recriar (configChanges mantém-se).

## A2 — Sistema de entrada

**Problema 1 (crítico, causa-raiz do editor morto em Android): o
emulação "1º dedo = rato esquerdo" está morta.**
- `PlatformSDL3.cpp:330` — `if (finger == 0)` — mas o SDL3 em Android
  **gera fingerID ≥ 1 sempre** (`SDL_androidtouch.c:64`:
  `fingerId = pointer_finger_id_in + 1`; comentário "Finger ID should be
  greater than 0"). O ramo `finger == 0` nunca executa: a emulação de
  rato nunca ativa.
- Consequência em cadeia:
  - `EditorFrameHook` usa `SDL_GetMouseState` (vygo-editor.cpp:181) — no
    Android o SDL3 **sintetiza** rato a partir do 1º dedo
    (`SDL_HINT_TOUCH_MOUSE_EVENTS`, default ON, `SDL_touch.c:270-282`) —
    o cursor do ImGui mexe, os botões da UI funcionam… **mas**:
  - `PumpCameraInput` (Runtime.cpp:361) lê `in.mouseDX/mouseDY`
    acumulados no `PumpEvents` — e o rato sintético do toque chega como
    `SDL_EVENT_MOUSE_MOTION` com `xrel/yrel` **zerados** (o SDL só envia
    posição; os deltas do InputState vêm de `e.motion.xrel`) e é
    **consumido pelo hook do ImGui** (vygo-editor.cpp:125-128 →
    `ImGui_ImplSDL3_ProcessEvent` retorna `true` → `PumpEvents` faz
    `continue`) → **a câmara nunca recebe orbit/pan**.
  - `mouseDown[Left]` também vem do FINGER_DOWN `finger==0` (morto) e do
    MOUSE_BUTTON sintético (consumido pelo ImGui) → `BeginGizmoDrag`/
    `ViewportDown` nunca disparam por toque.

**Problema 2: dedos ≥8 caídos silenciosamente** —
`InputState::SetTouch` (Platform.hpp:91-108) ignora `finger >= 8`; o
FINGER_UP com id ≥8 tenta limpar estado inexistente (`PlatformSDL3.cpp:341-357`).

**Problema 3: contagem incorreta de dedos ativos** — slots usados como
"índice de dedo" (fingerID arbitrário ≥1) → `touchCount` conta posições
de array, não dedos; `PumpCameraInput` lê `touchX[0]`/`touchX[1]` como
se fossem dedos 0 e 1: com um dedo real (id 1) no slot 1 e slot 0 vazio,
`touchCount=2`, o pinch lê `(0,0)` vs posição real → **zoom dispara
sozinho** e `ci.orbitDX=0` desliga a órbita.

**Problema 4: sem política explícita de consumo UI/viewport.**
O hook consome MOUSE_* e KEY_* (retorna true) para o ImGui; o resto segue
para a plataforma. A supressão de câmara é `io.WantCaptureMouse` no
EditorFrameHook — mas o `WantCaptureMouse` só sobe DEPOIS do evento
chegar ao ImGui com posição dentro de uma janela; o 1.º toque num botão
ainda não capturado no frame anterior ainda manipula a câmara por baixo
(janela ImGui deslizante). Regra nova: o hook decide o consumo; a
câmara fica suprimida se (UI captura) || (gizmo drag ativo).

**Correção planeada (sem duplicar eventos):**
1. PlatformSDL3: mapa fingerID→slot estável (primeiro-livre no DOWN,
   manter no MOTION, libertar no UP/CANCELED), guardar por-dedo lastX/Y
   e acumular deltas no próprio InputState (touchDX/touchDY por slot).
2. Emular rato a partir do **primeiro dedo ativo** (qualquer ID, não
   ID==0): posição + left down/up + **deltas por dedo**.
3. `PumpCameraInput`: pinch lê **os dois primeiros dedos ativos** (slots
   densos, contagem real) — nunca índices crus.
4. Hook do ImGui: consumir apenas o que é do ImGui (MOUSE_*/KEY_*/TEXT)
   e deixar FINGER_* seguir para a plataforma (o backend ImGui não usa
   FINGER).

## A3 — Seleção de objetos

**Problema (crítico): `kPickHalfExtent = 0.5f` fixo** (`Editor.cpp:19-21`).
AABB cúbica de meio-lado 0.5 para **todos** os objetos, ignorando:
- escala real do objeto (`scale` do VTransform);
- dimensões reais da mesh (cubos importados GLTF/GLB com dimensões
  quaisquer);
- objetos importados (bounds desconhecidos — nunca medidos).
Efeitos: objetos pequenos ficam com área de toque gigante; objetos
grandes ficam impossíveis de tocar (nada seleciona); dois objetos
próximos selecionam o errado.

**Correção planeada:** AABB a partir da world matrix + escala do
VTransform + extensão da mesh (meshName → tabela AABB por mesh;
importados: extensão do `ImportedModel` se disponível), com margem
mínima para área de toque.

## A4 — Gizmos

**Problema 1 (confirmado): diagonais adicionadas aos planos.**
- `Gizmo.cpp:555` — `lines.push_back({p00, p11, c}); // diagonal: mais visível`
  (planos do Move) e `Gizmo.cpp:597` (quadrado central do Scale).
  São os "triângulos inesperados" reportados: 3 planos × 1 diagonal
  cruzam o quadrado dos planos (e por aí acima o eixo diagonal do
  centro). Remover (planos ficam quadrados vazios, como editores 3D
  standard).

**Problema 2: profundidade das linhas.**
- `RenderSystem.cpp:369-370` — pipeline de linhas com
  `depthTestEnable=FALSE, depthWriteEnable=FALSE` — overlay SEM
  profundidade. Grelha, eixos, gizmos e diagonais **atravessam os
  objetos** (visíveis através de tudo). Foi assim que as diagonais dos
  planos "cortam" os objetos por trás.
- Política de profundidade a definir por categoria:
  - **Grelha do chão**: desenhada com depth test ON, write OFF (fica
    atrás dos objetos).
  - **Eixos/gizmos de manipulação**: depth test ON, write OFF —
    acompanham o objeto, ficam por trás da geometria própria (padrão
    Unity/Blender: gizmo semi-ocultável), nunca atravessam o objeto
    selecionado. [DECISÃO M9: gizmo por CIMA do objeto selecionado com
    depth test ON evita que os gizmos de trás apareçam à frente — ver 4.3]
  - **Geometria dos objetos**: pipeline PBR normal (depth ON, write ON).
- `BuildGizmoLines` camPos (Editor.cpp:334-340) e `SizeScaleForDistance`
  (Gizmo.cpp:152-158) estão corretos (tamanho constante no ecrã).

**Correção planeada:** remover as 2 diagonais; adicionar flag
`depthTested` por categoria de linha (grelha/eixos vs gizmo ativo);
pipeline de linhas com depth test ON para gizmos/eixos, OFF para overlay
HUD-like. Sem eliminação de gizmos.

## A5 — Câmara e navegação

**Problema 1: pinch com slots vazios (dedo fantasma).**
`Runtime.cpp PumpCameraInput` — `in.touchX[0]/[1]` indexados por slot
com IDs arbitrários ≥1. Um dedo (id 1) ocupa o slot 1; slot 0 vazio =
(0,0). `touchCount>=2` conta 2 "dedos" → pinch entre (0,0) e posição
real: distância muda com o movimento do dedo → **zoom dispara
sozinho**; `ci.orbitDX/DY=0` desliga a órbita. Com dois dedos reais, os
IDs 1 e 2 ocupam slots 1 e 2; `touchCount=3`, pinch lê slots 0,1 =
fantasma (0,0) + dedo 1 → zoom errático.

**Problema 2: órbita 1-dedo morta (via A2):** sem `mouseDX/DY` reais, o
canal primário `left→orbitDX/DY` nunca ativa por toque.

**Problema 3: sem pinch contínuo real (dois dedos) e sem foco por
toque.** `FocusSelected` existe (EditorUI) e `F`/`Home` por teclado;
touch não tem atalho.

**Correção planeada:** (corrigido por A2/A5 conjunto) pinch sobre os
DOIS primeiros dedos ativos (densos), delta do centro entre frames →
pan; delta da distância entre frames → zoom; um dedo → órbita (com
supressão por UI/gizmo). Botão "Foco" (F) adicionado à toolbar mobile.

## A6 — Importação de assets e SAF

**Problema 1 (crítico): divergência de raízes entre Java e nativo.**
- Java (`MainActivity.onActivityResult` L91): copia o modelo para
  `getFilesDir()/MeuProjeto/Assets/Imported` — raiz **interna**
  (`/data/data/com.vygo.engine/files`).
- Nativo (`vygo_android_jni.cpp:215-262`): `AndroidFilesDir()` prefere
  **`getExternalFilesDir(null)`** (raiz externa); `getFilesDir()` é
  apenas fallback 2. Se a externa estiver gravável (normal), o projeto
  vive em `/storage/emulated/0/Android/data/com.vygo.engine/files/MeuProjeto`.
  O import pendente procura `Assets/Imported/<name>` nessa raiz →
  **ficheiro não encontrado** → import falha silenciosamente ("Falhou a
  importar (ver Terminal)").
- Evidência cruzada: `vygo_android_jni.cpp:396` — comentário diz "Java
  copia o ficheiro SAF para <filesDir>/MeuProjeto/Assets/Imported" —
  mas não é o `filesDir` que o nativo usa.

**Problema 2: SAF persistente funciona** (`takePersistableUriPermission`,
prefs `projectsTree`) — verificado OK; sem garantia de re-validação por
reabertura (falta `getPersistedUriPermissions` check no arranque).

**Problema 3: o botão "Escolher ficheiro…" abre o seletor SAF de
MODELO (REQ_IMPORT_MODEL), mas o campo de texto continua com caminho
desktop-like e o "Importar" continua tentando esse caminho — dois
fluxos paralelos confusos** (EditorUI.cpp:930-950).

**Problema 4: nenhum feedback pós-import** na UI (só Terminal). Sem
popup de sucesso/falha específico do SAF; a UI de Assets não lista o
importado até reabrir.

**Correção planeada:** o Java copia para a MESMA raiz que o nativo usa
(consultar `AndroidFilesDir()` via JNI — expor um helper
`vygoGetFilesRoot()`; a Activity copia para lá); validação do URI;
popup de erro compreensível; listagem atualizada.

## FASE B — Layout Android atual (auditoria)

`EditorUI::Draw()` MobileLandscape (EditorUI.cpp:181-209):
- Painéis dockados com **larguras percentuais fixas** (26%/30%/34%) —
  "esticados para ocupar a largura", não reorganizados.
- Sem recolha (painéis sempre presentes tapando a viewport: 26%+30% =
  56% do ecrã tapado permanentemente).
- Assets/Console flutuantes sobrepostos à viewport, posições fixas em
  pixels (L199-207) — em resoluções diferentes sobrepõem-se mal.
- Toolbar com muitos botões pequenos (texto 13px), sem área de toque
  ≥40px; "Pasta SAF…" dentro da toolbar.
- Sem tabs inferiores; sem colapso; sem adaptação a tablets vs telemóveis
  (mesmo layout em ambos).
- Desktop preservado (case Desktop L155-179 intacto — regra respeitada).

**Correção planeada (FASE B):** novo layout MobileLandscape real:
- Toolbar compacta com botões-alvo (tamanho ≥44px, spacing 6px).
- Hierarquia recolhível à esquerda (largura fixa recolhida ~40px);
  Inspector recolhível à direita; painéis inferiores em Tabs
  (Assets | Terminal) numa faixa inferior recolhível.
- Viewport central com o máximo de espaço; painéis laterais
  sobrepostos (não fixos) quando recolhidos.
- Safe area Android respeitada (SafeOrigin/SafeSize já existentes).
- Desktop layout intacto (regra: não sacrificar desktop).

## Pendências conhecidas (não corrigidas neste marco)

- Windows `assets` 0xc0000409 — pré-existente desde o M6 (declarado no
  M7/M8); investigação própria.
- Recriação de undo de DeleteObject não re-parenta (limitação
  documentada em Editor.cpp:641-645).
- ImGui InputText com IME Android completo (DragFloat ok, texto
  multibyte por validar em device).

---

# CORREÇÕES E RESULTADOS (pós-auditoria) — MARCO 9

## Correções implementadas (ficheiro → o quê)

1. **A1 orientação** — `AndroidManifest.xml`: `sensorLandscape` em ambas
   as activities (era `fullSensor`); `MainActivity.java`: `onCreate` e
   `onResume` fixam `SENSOR_LANDSCAPE` (o `onResume` ANTIGO libertava
   para `FULL_SENSOR` → voltava a portrait ao regressar do SAF/background).
2. **A2 entrada** —
   - `Platform.hpp`: slots por dedo (não indexados por fingerID);
     `touchCount` = dedos ATIVOS; `touchDX/DY` por slot; `LeadFinger()`;
     `ActiveFingers()`; EndFrame limpa deltas.
   - `PlatformSDL3.cpp`: mapa windowID→{fingerID→slot} (down atribui,
     up liberta); o dedo LEAD emula o rato esquerdo COM deltas; UP
     liberta; CANCELED = UP. (O fingerID≥1 do Android nunca mais é
     indexado diretamente.)
   - `vygo-editor.cpp`: hook ImGui deixa FINGER_* passar (política de
     consumo M9/A2 documentada no código).
3. **A5 pinch** — `Runtime.cpp`: `ActiveFingers(2)` (dedos reais
   ativos, imune a buracos), distância L2, pan pelo centro do par;
   estado por instância. `<cmath>` adicionado.
4. **A3 picking** — `Editor.cpp`: AABB real (half-extents da mesh via
   provider — AssetManager devolve `MeshData::bounds` dos importados;
   builtin 0.5 — transformados pelos 8 cantos pela `WorldMatrix`);
   `Editor.hpp`: `SetMeshHalfExtentsProvider`; ligação em
   `vygo-editor.cpp`.
5. **A4 gizmos** — `Gizmo.cpp`: removidas as diagonais dos planos
   (L555) e do quadrado central do Scale (L597);
   `RenderSystem.cpp`: pipeline de linhas com `depthTestEnable=TRUE`
   (write OFF) — gizmos ficam atrás dos objetos.
6. **A6 SAF** — `vygo_android_jni.cpp`: novo export
   `nativeGetFilesRoot()` (raiz nativa); `MainActivity.java`: copia o
   modelo para `nativeGetFilesRoot()/Assets/Imported` (mesma raiz do
   AssetManager), valida tipo/cópia, Toast de erro (nunca crash).
7. **FASE B layout** — `EditorUI.cpp`: `DrawLandscapeMobile()`
   (toolbar compacta, painéis recolhíveis com rails, tabs inferiores
   Assets|Terminal, botões Foco/Vista); `EditorUI.hpp`: `m_bottomTab`.

## Testes executados

- `tests/test_android9.cpp` (NOVO, 15/15): slots de dedos (IDs
  arbitrários, levantar um de dois, cancelamento, deltas), picking AABB
  real (escala grande/pequena, sobreposição, hierarquia), gizmos sem
  diagonais (contagem de linhas), câmara (pinch/órbita/pan), layout.
- Regressão desktop: 10/10 suites existentes + E2E com janela real
  (xvfb+lavapipe): "VYGO_BOOT_007 Vulkan ativo" (desktop 1280x640 e
  mobile 1024x640 com screenshot).
- CI (push): ANDROID (gates: sensorLandscape, `nativeGetFilesRoot`,
  ABI/DT_NEEDED), LINUX gcc+ASan, WINDOWS (MSVC).

## Problemas ainda pendentes

1. **DEVICE_REQUIRED** (sem dispositivo físico neste ambiente): todos
   os critérios de toque/visual/SAF das tabelas do
   `ANDROID_ACCEPTANCE_TESTS.md` — validar instalando o APK do artefacto.
2. Windows `assets 0xc0000409` — PREEXISTENTE (antes do M6; não
   regressão M9; investigação própria).
3. Undo de DeleteObject não re-parenta (limitação conhecida, Editor.cpp).
4. IME Android com texto multibyte em InputText (DragFloat ok).
