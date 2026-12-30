# Auditoria PR #4 — comandos Android/objectos

Data: 2026-12-25 · Branch `feature/comandos-android-objectos` @ 398081c
Método: leitura integral do núcleo (engine/), runtime/, android/, testes e CIs;
validação local com build Linux + lavapipe + Xvfb (baseline: 15/15 ctest PASS,
E2E do editor com screenshot OK). CIs: `build.yml` (Linux gcc + lavapipe,
Linux ASan, Windows MSVC), `android.yml` (APK assembleDebug + gates de
símbolos/DT_NEEDED), `android-diagnostic.yml` (emulador quando há KVM).

Convenção do relatório por plataforma: **PASS** = testado automaticamente;
**FAIL** = teste automático falhou; **NOT TESTED** = exige dispositivo/emulador
ou não é aplicável à plataforma. Este ficheiro acompanha cada bloco no commit
respectivo; a coluna "antes" descreve o estado auditado em 398081c.

## Resumo por bloco (afectação de plataformas/CI)

| Bloco | Android | Windows/Linux | CIs afectadas |
|---|---|---|---|
| 8 Crash | novo (Definições + ApplicationExitInfo) | núcleo novo (ficheiros + aviso arranque) | as 3 (novo ficheiro no núcleo + Java) |
| 1 Crash ao importar | correção RecreateSurface | núcleo (fences/guards partilhados) | build.yml (Linux/Windows), android.yml |
| 2 Import p/ projecto aberto | correcção Java + erro real | núcleo já resolvia relativo | android.yml (validação APK), build.yml (testes assets) |
| 3 Imagens + áudio | UI de lista/prévia/reprodução | lista + prévia ImGui + reprodução (núcleo) | as 3 |
| 4 Novo projecto | ecrã novo (nome/pasta/repetidos) | rejeição de nome repetido no núcleo | build.yml (testes), android.yml |
| 5 Câmara | botões Orbitar/Pan/Zoom (não existiam) | botões já existem (auditoria confirma) | android.yml + testes android9 |
| 6 Gravar/reabrir | usa núcleo | teste automático novo (round-trip) | build.yml |
| 7 Luzes | inspector já existe; gizmos melhorados | núcleo: spot inner + sRGB; capturas | as 3 (shader + UBO partilhados) |
| 9 Mundo/grelha | núcleo partilhado | núcleo partilhado + teste 5000 u | as 3 (render) |
| 10 Terminal | capturas printf/SDL/Java + scroll/copiar | capturas stdio + copiar | as 3 |

## Auditoria detalhada (estado "antes")

### 8 — Captura de crash (antes: NADA)
- **Android/Windows/Linux:** não existe qualquer captura: sem handler de
  sinais nativos, sem `set_terminate`, sem ficheiro de crash, sem
  `ApplicationExitInfo`, sem ecrã nas Definições. Falhas sem crash (import,
  gravação, shaders) vão para o ring de diagnóstico (RAM, 2048 registos) —
  perdem-se ao fechar a app.
- **Plataformas afectadas:** as três (núcleo novo em VDiagnostics + camada de
  plataforma para a pasta de ficheiros; UI de listagem apenas Android).

### 1 — Fecho ao importar (antes: bug activo)
- O caminho de retorno do selector SAF (EXPOSED/RESTORED →
  `Runtime::RenderOneFrame` → `RenderSystem::RecreateSurface`) destrói a
  superfície ANTES de garantir a nova; se a recriação falhar, a swapchain fica
  com handles mortos e `RenderFrame` chama `vkAcquireNextImageKHR` com
  `VK_NULL_HANDLE` (UB/crash no driver). Além disso, `vkResetFences` antes do
  acquire + saída antecipada deixa a fence sem sinal → próximo
  `vkWaitForFences` bloqueia para sempre (ANR ⇒ "a app fecha").
- **Plataformas afectadas:** Android (sintoma); o mesmo código de fences corre
  em Windows/Linux (o desktop nunca destrói a superfície no restauro — usa
  `NotifyResize` — mas o hazard das fences existe em todas).

### 2 — Import para a raiz do projecto (antes: sempre MeuProjeto)
- `MainActivity.onActivityResult(REQ_IMPORT_MODEL)` copia para
  `nativeGetFilesRoot()` = `AndroidFilesDir()/MeuProjeto` — ignora o projecto
  aberto (troca P2/SAF muda a raiz do `AssetManager`; o import continua a
  escrever na raiz antiga ⇒ asset "desaparece").
- O núcleo já resolve caminhos relativos à raiz do projecto
  (`AssetManager::BindProject` + `AssetPath`), incluindo `.gltf` + `.bin` +
  texturas externas (cgltf resolve URIs relativos ao ficheiro-fonte) e
  instanciado por `EditorCommands::InstantiateImportedModel` (C2).
- `EditorJni.importResult()` existe mas NINGUÉM faz poll — o erro real do
  import nunca chega ao ecrã.
- **Plataformas afectadas:** Android (Java); núcleo já correto (desktop usa a
  mesma via com caminhos relativos).

### 3 — Imagens e áudio (antes: só modelos)
- `AssetManager` só conhece `Model` (`.glb/.gltf/.v3d`); imagens PNG/JPG só
  entram como texturas de materiais GLTF; áudio não existe (o módulo Audio é
  apenas um código de diagnóstico). Sem lista, sem pré-visualização, sem
  reprodução. `stb` vendorizado apenas com `stb_image.h` (sem stb_vorbis).
- **Plataformas afectadas:** as três (núcleo: import/lista/metadata;
  interfaces: pré-visualização ImGui no desktop, prévia/reprodução nativa no
  Android).

### 4 — Novo projecto (antes: sem ecrã, nome automático)
- Android: `newProject()` gera `"Projeto" + millis%1000` e cria
  silenciosamente; não pede nome/pasta; não recusa repetidos (o
  `ProjectManager::Create` do núcleo NEM rejeita directório já existente com
  manifesto — sobrescreve). A pasta SAF é lembrada em prefs (`projectsTree`).
- Desktop: projectos criam-se por CLI (`--project`); sem ecrã (não faz falta).
- **Plataformas afectadas:** Android (ecrã); núcleo (validação de repetidos).

### 5 — Câmara (antes: botões só no desktop)
- Gestos confirmados (auditoria de `PlatformSDL3` + `Runtime::PumpCameraInput`):
  1 dedo arrasta = orbita; 2 dedos = pinch (zoom) + pan; roda = zoom; RMB/shift
  = pan. Ferramenta Nav (`CamNav`: Orbit/Pan/Zoom) muda o significado do
  arrasto primário — botões Orbitar/Pan/Zoom JÁ existem na toolbar ImGui
  (desktop) mas NÃO existem na UI Android. `InputState` documenta os slots
  por dedo (M9/A2) e o pinch usa `ActiveFingers` (imune a buracos).
- **Plataformas afectadas:** Android (botões novos); desktop confirma via
  teste `android9` (gestos) + teste novo do modo de navegação.

### 6 — Gravar e reabrir (antes: cenas sim, assets NÃO)
- `.vscene` serializa hierarquia completa + VTransform/VMeshRenderer/VCamera/
  VLight + câmara activa. MAS ao reabrir, `SceneRenderer::CollectFrame` só
  desenha o asset SE já estiver no cache RAM do `AssetManager` — o cache
  nasce vazio ⇒ objectos importados reabrem a desenhar o mesh fallback
  ("cube"). Não há re-import lazy. Não há teste automático de round-trip
  completo (objectos+componentes+assets).
- **Plataformas afectadas:** as três (núcleo: import lazy + listagem de
  projecto; teste novo em ctest + passo E2E na CI Linux).

### 7 — Luzes (antes: 3 tipos mas spot inner ignorado + gama dupla)
- `VLight` (dir/point/spot) existe, ilumina via UBO `set=1` e o inspector
  (ImGui + Android) edita cor/intensidade/alcance/ângulos. **pbr.frag ignora o
  ângulo interno do spot** (`cInner = min(cOuter+0.08, 0.999)` — valor
  inventado no shader). Texturas de cor são amostradas como UNORM e usadas
  directamente: como a saída aplica gama (pow 1/2.2), o pipeline codifica
  DUAS VEZES as texturas sRGB (fica "lavado") — falta a conversão sRGB→linear
  na amostragem (sem tocar em normal/metal-rough). Ícones tocáveis existem
  (linhas + `PickObject` raio-esfera), gizmo de spot é um cone curto
  (comprimento `range*0.12`, sem alcance real nem cone interno).
- **Plataformas afectadas:** as três (shader/UBO partilhados); capturas na CI
  Linux; inspector/gizmos partilhados.

### 9 — Mundo e grelha (antes: 20x20, far 200, zoom 500)
- Grelha: `MakeGrid(10)` estático (21x21 células) sempre na origem. Câmara do
  editor: `far=200`, `ClampDistance` máx 500, `near=0.1` fixo. VCamera
  (componente): `far=100`. Pan escala com a distância (`m_distance *
  m_panSpeed`) ✓; zoom multiplicativo ✓. O inspector ImGui limita posição a
  ±10000 (limite artificial). Sem teste a 5000 unidades; sem documentação de
  precisão.
- **Plataformas afectadas:** as três (núcleo do renderer + câmara).

### 10 — Terminal (antes: só o ring de diagnóstico)
- Desktop (ImGui): severidade mínima + filtro de texto + Auto + Limpar;
  linhas completas (TextWrapped + scrollbar horizontal). Android: últimas
  **200** linhas do ring (BuildSnapshot) e destas só as últimas **100**
  mostradas; auto-scroll incondicional (salta quando o utilizador está a ler
  para cima); sem copiar; filtro só de severidade (3 estados).
- **O que se perde (auditoria):** (1) `printf`/`stderr` do C++ e os stage
  logs vão para o logcat/stdout e NUNCA para o terminal (o ring só recebe
  `Report()`); (2) logs da SDL (SDL_Log) não têm callback; (3) erros Java
  ficam só no logcat; (4) mensagens de erros Vulkan do CheckVkResult vão só
  para stderr; (5) Lua `print` vai para stdout; (6) o ring corta registos
  antigos acima de 2048; o terminal Android corta para 200/100.
- **Plataformas afectadas:** as três (captura stdio/SDL no núcleo; Java→ring
  via JNI; UIs: copiar/filtro/scroll nas duas interfaces).

## Regras respeitadas em toda a entrega

- Núcleo partilhado: toda a funcionalidade nova vive em `engine/` (sem cópias
  por plataforma); Android usa Java Views, Windows/Linux usam Dear ImGui, e
  ambos chamam as MESMAS camadas (`EditorCommands`, `AssetManager`,
  `CrashCapture`, `Runtime`).
- Caminhos: a pasta de ficheiros da app passa por `vp::AppFilesDir()` (única
  camada de plataforma); projectos/cenas continuam relativos
  (`AssetPath`/`ProjectManager`).
- Sem física, sem Lua novo.
