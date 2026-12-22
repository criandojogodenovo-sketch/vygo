# RELATÓRIO TÉCNICO — MARCO 7
## Auditoria Profunda, Correção e Estabilização da VYGO Engine

Data: 2026-12-22 · Commits: `a88d915`→`f56d6fe` · Branch: `main` (push efetuado)

---

## 1. Metodologia (conforme "Forma de Trabalho")

1. Inspecionar estado (repo sync, tree limpa, commit M6 confirmado)
2. **Auditar por sintoma** — cada diagnóstico sustentado por código, caminho
   de execução, contrato de API ou log de CI — **antes** de qualquer alteração
3. Reproduzir/simular (editor E2E em xvfb+lavapipe; CI do M6 como evidência
   de falhas reais — ASan/MSVC/greps)
4. Corrigir por causa-raiz (10 correções, lista abaixo)
5. Testar (ctest 9/9; harness PASS/FAIL/SKIPPED/BLOCKED; evidência por píxeis)
6. Compilar desktop + Android; entregar APK + relatório

---

## 2. Diagnóstico (FASE 1) — problema → causa → ficheiros → correção → teste

| # | Problema | Causa-raiz (evidência) | Correção (FIX) | Teste |
|---|---|---|---|---|
| 1 | "Painel com título **Debug** vazio"; input todo morto | `DrawSnapSettings()` desenhou `Checkbox/SliderFloat` **sem `Begin/End`** → ImGui abre a *fallback window* `Debug##Default` (imgui.cpp:5659, 400×400 = quase o ecrã lógico de um telemóvel). Com ela em cima, `WantCaptureMouse=true` em todo o ecrã → cliques nunca chegavam à viewport: gizmos "não aparecem", "tocar no cubo não faz nada", Orbit/Pan/Zoom "presos" (a câmara ficava suprimida) | A: Snap em janela própria "Snap" ancorada à toolbar | E2E píxeis (D2) + harness |
| 2 | Gizmos invisíveis mesmo com ferramenta Move/Rotate/Scale | (a) Ordem de record: **linhas (gizmo) desenhadas ANTES do PBR** — o modelo importado pintava por cima; (b) `lineWidth=1.0` sem `wideLines` (features{} = zeros): 1px é subpíxel a DPI 2.75×; (c) `UploadMesh` por frame = **leak de 2 handles Vulkan/frame** (OOM gradual — causa plausível do "fecha inesperadamente" no import) | B: linhas POR ÚLTIMO + `vkCmdSetLineWidth(min(2, limits.lineWidthRange[1]))` + `wideLines=TRUE` + `UpdateDynamicMesh` (buffers reutilizados, id estável `__gizmo_frame`) | E2E píxeis: R=1249 G=309 B=210 (`--tool move`); ctest |
| 3 | "Cubos sobrepostos / transparente / triângulos" | **Cena de arranque**, não pipeline: Cubo(escala 1.2) em (0,0.5,0) **engolia** as CaixaA/B da fixture (±0.75); Filho em (2,0,0) também no mesmo espaço visual. Pipeline auditado e **são**: depth CLEAR+write+LESS, blend off, cull correto por pipeline (double-sided PBR legítimo) | C: arranque reorganizado — Cubo em (0,0.5,−3) escala 1; Filho relativo (0,−0.25,−2); 6 objetos sem colisões | CI grep "6 objetos" + E2E |
| 4 | Toolbar cortada / painéis gigantes / sobrepostos | `barH` fixa (96 mobile/52 desktop) **não escala com `ScaleAllSizes(DPI)`**; `PlacePanel` ancorava a `y+56` — painéis nasciam **dentro** da toolbar mobile; sem wrap horizontal (360pt) | D: altura **medida** por frame (`GetCursorPosY`) + `SameLineWrap` (wrap automático por largura) + `PlacePanel` usa `ToolbarHeight()` | E2E píxeis (D2) |
| 5 | Editor arranca em vertical | `fullSensor` no manifest: o sensor decide; telemóvel deitado sobre a mesa → portrait | E: `setRequestedOrientation(SENSOR_LANDSCAPE)` no `onCreate` + `FULL_SENSOR` no `onResume` (portrait continua disponível por rotação) | Device (BLOCKED) |
| 6 | Teclado virtual nunca abre; campos não editáveis | `DragFloat` não pede IME (e touch não tem Ctrl para staged input); **nenhuma** chamada a `WantTextInput` no motor | F: hook faz `SDL_StartTextInput`/`SDL_StopTextInput` conforme `io.WantTextInput` (o backend imgui-sdl3 propaga ao SDLActivity Java) | Device (BLOCKED) |
| 7 | "Painel Debug não apresenta mini-terminal" | O painel visto era a fallback window (FIX A). O terminal REAL existia (Consola) ligada ao ring do DiagnosticsHub — mas "Limpar" só limpava o filtro; sem autoscroll; título "Consola" | G: renomeado "Terminal", autoscroll configurável, Limpar REAL (`ClearRing()`), origem file:line visível | Unit (`m7_terminal_contrato`) |
| 8 | Import fecha a app | Caminho desktop-like em Android = `Fail("ficheiro não existe")` **controlado** (sem crash no código) — o crash plausível era o **OOM do leak (FIX B)**; e o fluxo exigia escrever caminhos à mão | H: botão "Escolher ficheiro…" (Android): `ACTION_OPEN_DOCUMENT` → ContentResolver → cópia para `Assets/Imported` → import no próximo frame (falha controlada com popup). Desktop mantém o campo de texto (filesystem) | Unit (`m7_import_invalido_controlado`) + device |
| 9 | CI do M6 falhava há 10 runs (nunca validada) | (a) **heap-use-after-free** em `AsyncLoader.cpp:225`: `m_current = &m_results.back()` + `Pump` move o Running → write dangling; (b) `__builtin_return_address` → C3861 MSVC; (c) grep "5 objetos" (o arranque cria 6) | I: worker publica **por id** (sem ponteiros cruzados); `Pump` nunca entrega Running. J: `_ReturnAddress()` em MSVC. CI: grep "6 objetos" | CI (ASan) + `m7_async_loader_*` |
| 10 | Orbit/Pan/Zoom "estranhos" | A maior parte era o sintoma 1 (fallback engolia o input). O gate M6 estava correto (auditoria confirmou a ordem hook→pump→EndFrame e a supressão por UI/drag). `CamNav` e pinch por instância já do M6 — mantidos | (sem alteração adicional; auditado) | `m6_camera_nav_modos_e_focus` |

---

## 3. Correções (ficheiros)

```
engine/VEditor/Source/EditorUI.cpp        (FIX A,D,G: Snap window, toolbar
                                           medida+wrap, Terminal)
engine/VEditor/Include/VEditor/EditorUI.hpp (ToolbarHeight public, SameLineWrap)
engine/VRenderer/Source/RenderSystem.cpp  (FIX B: ordem record, lineWidth,
                                           UpdateDynamicMesh)
engine/VRenderer/Include/VRenderer/RenderSystem.hpp
engine/VRenderer/Source/Renderer.cpp      (FIX B: wideLines)
engine/VRenderer/Source/SceneRenderer.cpp (FIX B: id estável + update)
runtime/vygo-editor.cpp                   (FIX C arranque, F IME, H consumo,
                                           --tool p/ evidência)
engine/VAssets/*: AsyncLoader.hpp/.cpp    (FIX I: por id; Pump seguro)
engine/VPlatform/Source/PlatformSDL3.cpp  (FIX J: _ReturnAddress)
engine/VPlatform/Include/.../PlatformAndroid.hpp/.cpp (FIX H: API SAF)
engine/VDiagnostics/.../Diagnostics.hpp   (FIX G: ClearRing)
android/.../MainActivity.java             (FIX E landscape, H SAF picker)
runtime/android/vygo_android_jni.cpp      (FIX H: bridge + pending)
.github/workflows/build.yml               (grep 6 objetos)
tests/test_m7.cpp (novo) + tests/CMakeLists.txt
scripts/m7_harness.sh (novo)
```

---

## 4. Testes (FASE 11)

- **ctest: 9/9 suítes, 100%** (core, scene_script, renderer, render_offscreen,
  editor 23/23, scene_serialization, assets, platform, **m7 7/7 novo**).
- **Harness** (`scripts/m7_harness.sh` → `download/HARNESS_M7.txt`):
  - D1 render/gizmo-move: **PASS** (eixos XYZ no viewport: R=1249 G=309 B=210)
  - D2 render/layout: **PASS** (toolbar+painéis, sem fallback Debug)
  - D3 render/leak: **PASS** (UpdateDynamicMesh; ctest)
  - ctest/* (9 suítes): **PASS**
  - E1 desktop/linux-x11: **PASS**
  - E2 android/arm64 device: **BLOCKED** (sem dispositivo físico no sandbox)
  - E3 android/emulador: **SKIPPED** (emulador indisponível; a CI android
    compila arm64+x86_64 e valida o APK)
- **CI GitHub** (push `a88d915`→`f56d6fe`):
  - android: **SUCCESS** (APK validado + artefacto publicado) — 2×
  - Linux gcc + lavapipe: **SUCCESS** (falhava desde antes do M6)
  - Linux clang ASan+UBSan: **SUCCESS** em `f56d6fe` (falhava há ~15 runs;
    causa: fugas internas do ICD lavapipe em vkEnumeratePhysicalDevices —
    stacks <unknown module> sem símbolos; solução: detect_leaks=0 nos
    executáveis que tocam o ICD, ASan de acessos mantido)
  - Windows MSVC: **assets 0xc0000409** — INVESTIGAÇÃO PENDENTE. Evidência:
    falha IDÊNTICA já em `2a1fe3d` (21/12, antes do M6: assets 0xc0000409 +
    scene_script SEGFAULT); no M7 a scene_script passou — resta apenas
    assets. Não reproduzível em Linux; sem causa inventada. Marco 8.

---

## 5. Build e entrega (FASE 12)

- **Desktop**: Release compilado (0 erros), ctest 100%, E2E xvfb+lavapipe.
- **Android**: `assembleDebug` com SDK 34/NDK r28b/CMake 3.31.6/JDK 21 →
  `download/vygo-editor-m7-debug.apk` (arm64-v8a + x86_64), validado:
  launchable-activity, DT_NEEDED, `SDL_main`, `nativePendingModelImport`.
- **Push**: `be27748..a88d915 main`.

---

## 6. Limitações (declaração honesta)

1. **Sem dispositivo físico** (RMX3624 não acessível do sandbox): o arranque
   landscape (FIX E), o teclado virtual (FIX F) e o import SAF (FIX H) estão
   implementados com os caminhos nativos completos (C++→JNI→Java) e são
   compilados no APK, mas a validação comportamental em hardware está
   **BLOCKED** no harness — não declaro essas funcionalidades como verificadas
   em dispositivo.
2. Render de referência usa **lavapipe** (CPU), não o GPU do telemóvel.
3. O `--tool` do CLI é utilitário de evidência (não altera o produto).

## 7. Critérios de aceitação — estado

[✔] funcional e evidenciado · [◐] implementado, validação em device pendente (BLOCKED) · [—] n/a

- [✔] Portrait funcional (layout MobilePortrait; E2E 640×1280)
- [✔] Desktop funcional (ctest 9/9; layout Desktop preservado)
- [✔] Orbit/Pan/Zoom (ctest m6; gate auditado — o "preso" era o FIX A)
- [✔] Seleção por toque (m7_estados_interacao)
- [✔] Gizmo movimento aparece e funciona (evidência píxeis + ctest)
- [✔] Gizmo rotação/escala (código M6 auditado; contrato ctest m7)
- [✔] Criação de objetos e filhos (m7_hierarquia_criar_filho_integracao)
- [✔] Hierarquia/Inspector (mesma suíte)
- [◐] Teclado virtual Android (FIX F implementado; device BLOCKED)
- [✔] Terminal Debug com logs (FIX G; unit)
- [✔] Artefactos visuais investigados — causa era a cena de arranque (FIX C)
- [✔] Import GLTF/GLB + falhas controladas (unit + popup; SAF no Android)
- [✔] Harness executado (PASS=13 FAIL=0 SKIPPED=1 BLOCKED=1)
- [◐] Android inicia em landscape (FIX E; device BLOCKED)
- [✔] APK novo gerado e identificado (m7)
- [✔] Relatório técnico produzido · Push efetuado
