# ARQUITETURA DO EDITOR ANDROID — VYGO ENGINE

Como o input, a câmara, o picking, os gizmos e o SAF fluem no Android.
Atualizado no MARCO 9. Mantido nos próximos marcos.

```
┌───────────────────────────── processo com.vygo.engine ─────────────────────┐
│                                                                            │
│  Java (MainActivity)                    Nativo (libvygo-editor.so)         │
│  ────────────────────                   ───────────────────────────        │
│  SDLActivity (org.libsdl)               SDL_main (vygo-editor.cpp)         │
│    └ ANativeWindow + SDL_Window          ├ Runtime (VRuntime)              │
│  MainActivity extends SDLActivity         │   ├ Platform (SDL3)            │
│    ├ SAF: pickProjectsFolder()           │   ├ Renderer (Vulkan)          │
│    ├ SAF: pickModelFile()                │   ├ RenderSystem + SceneRend.  │
│    ├ onActivityResult → copia            │   ├ Scene (VScene)             │
│    │   para <raiz nativa>/MeuProjeto/    │   └ Scripts (Lua)              │
│    │   Assets/Imported/ (A6)            │                                │
│    ├ nativeGetFilesRoot() ────────────►  │ AndroidFilesDir() (JNI)        │
│    │   devolve a MESMA raiz do nativo    │   = getExternalFilesDir|null   │
│    │                                     │     com fallback getFilesDir   │
│    └ nativePendingModelImport(rel) ───►  │ AndroidPendModelImport         │
│                                          │ → consumido no EditorFrameHook │
│                                          │   (AndroidTakePendingModel..)  │
└────────────────────────────────────────────────────────────────────────────┘
```

## 1. Entrada (Android Touch → … → Editor)

O percurso completo (M9):

1. **Linux input → SDL3 (Java `SDLSurface.onTouch` → `Android_OnTouch`)**:
   em `SDL_androidtouch.c`, o fingerID do SO é transformado:
   `fingerId = pointer_finger_id_in + 1` — **≥1 sempre, arbitrário**.
2. **PlatformSDL3.PumpEvents** (`engine/VPlatform/Source/PlatformSDL3.cpp`):
   mapa por janela `m_touchMaps[windowID]` atribui um **slot 0..7** a cada
   fingerID no DOWN (primeiro livre) e mantém-no até UP/CANCELED
   (`TouchSlotForId`/`AcquireTouchSlot`/`ReleaseTouchSlot`).
3. **InputState** (`engine/VPlatform/Include/VPlatform/Platform.hpp`):
   `touchDown/touchX/touchY/touchDX/touchDY` por slot;
   `touchCount` = dedos ATIVOS (não limite de slots);
   `LeadFinger()` = menor slot ativo; `ActiveFingers(out, n)` = primeiros
   n dedos ativos.
4. **Emulação de rato** (M9/A2): o dedo `LeadFinger()` alimenta
   `mouseX/Y`, `mouseDown[Left]`, `mousePressed[Left]` e — no MOTION —
   `mouseDX/DY` acumulados a partir dos deltas do dedo. O rato sintético
   do SDL3 (`SDL_HINT_TOUCH_MOUSE_EVENTS`) não traz xrel/yrel e é
   consumido pelo hook do ImGui antes da plataforma; a emulação própria
   garante que a CÂMARA e o EDITOR recebem o movimento por toque.
5. **Hook do ImGui** (`EditorSDLEventHook`, `runtime/vygo-editor.cpp`):
   **política de consumo M9/A2** — MOUSE_*/KEY_*/TEXT são consumidos pelo
   ImGui (retorna true); **FINGER_* passam sempre** para a plataforma
   (o backend ImGui não os usa). Sem duplicação de eventos.
6. **Arbitragem câmara/UI** (`EditorFrameHook` → `SetCameraInputSuppressed`):
   a câmara fica suprimida se `io.WantCaptureMouse` (UI tem o input) ou
   se `ManipulationActive()` (drag de gizmo). O mesmo dedo nunca manipula
   o objeto E orbita a câmara.

## 2. Câmara (órbita/pan/zoom/pinch/foco)

- `Runtime::PumpCameraInput` (`engine/VRuntime/Source/Runtime.cpp`):
  - 1 dedo → canal primário (órbita por defeito; pan/zoom conforme a
    ferramenta da toolbar: `SetCameraNavMode`).
  - 2 dedos → `ActiveFingers(2)`: pinch = delta da distância L2 entre os
    dois dedos → `zoomDelta`; centro do par → pan. `orbitDX/DY` zerados
    (2 dedos nunca orbitam).
  - Estado do gesto POR INSTÂNCIA (`m_pinchLastDist/Cx/Cy`), reposto
    quando os dedos levantam.
- `vo::CameraController` (`engine/VObjects/Source/CameraController.cpp`):
  esféricas (yaw/pitch/distance) em torno de `m_target`; `ClampPitch` e
  `ClampDistance` limitam; `Update(CameraInput, dt)` aplica.
- **Foco/Vista**: botões na toolbar M9 (`FocusSelected`/`ResetView` em
  `EditorUI`), além de F/Home no teclado (desktop).

## 3. Picking (seleção)

`ved::Editor::PickObject` (`engine/VEditor/Source/Editor.cpp`):
- AABB REAL por objeto: half-extents LOCAIS da mesh (provider
  `SetMeshHalfExtentsProvider` — o editor liga-o ao AssetManager, que
  devolve `MeshData::bounds` do modelo importado; builtin "cube" = 0.5)
  transformados pelos 8 cantos pela `WorldMatrix()` (inclui a escala do
  `VTransform` e a dos pais).
- Slab test raio vs AABB; escolhe o `t` mínimo (objeto mais próximo).
- Pela hierarquia: clicar na árvore chama `Select(id)` (mesma API).

## 4. Gizmos (desenho + profundidade)

- `ved::Gizmo` (`engine/VEditor/Source/Gizmo.cpp`): picking por
  distância raio-segmento (eixos), raio-plano (planos do Move; círculos
  do Rotate; centro uniforme do Scale). Picking e desenho partilham a
  MESMA convenção de espaço (Global/Local). `SizeScaleForDistance`
  mantém tamanho aparente constante.
- M9/A4: **sem diagonais** nos quadros dos planos e no quadrado central
  (eram os "triângulos inesperados").
- Profundidade (`RenderSystem.cpp`): pipeline de linhas com
  `depthTestEnable=TRUE, depthWriteEnable=FALSE` — grelha, eixos e
  gizmos ficam ATRÁS dos objetos que os tapam (antes: overlay sem
  profundidade, atravessavam tudo). A geometria usa o pipeline PBR
  (depth test+write). Ordem de submissão: PBR → linhas.

## 5. SAF (Storage Access Framework)

- Escolher pasta de projetos: `MainActivity.pickProjectsFolder()`
  (ACTION_OPEN_DOCUMENT_TREE) → `takePersistableUriPermission` →
  `nativeSetProjectsTree(uri)`. Persistido em SharedPreferences
  (`getSavedProjectsTree`).
- Importar modelo: `pickModelFile()` (ACTION_OPEN_DOCUMENT, MIME
  gltf/glb) → `onActivityResult` copia para
  **`nativeGetFilesRoot()`/Assets/Imported/** (M9/A6: a MESMA raiz que
  o nativo usa; antes era getFilesDir fixo → divergência) →
  `nativePendingModelImport("Assets/Imported/<nome>")` → o
  `EditorFrameHook` consome no próximo frame →
  `AssetManager::ImportModel` (nunca parse de content:// direto).
- Erros: Toast + logcat (nunca crash; validação de tipo .gltf/.glb,
  cópia vazia, diretório inacessível).

## 6. Layout (FASE B)

`EditorUI::UpdateLayout(w, h)`: `≥1100` → Desktop; `w≥h` →
MobileLandscape; senão MobilePortrait.
- Desktop: painéis dockados clássicos (intactos).
- MobileLandscape (M9): `DrawLandscapeMobile()` — toolbar compacta
  (medida real), Hierarquia/Inspector recolhíveis com rails (46px) nas
  bordas, faixa inferior com tabs Assets|Terminal (recolhível, 46px),
  botões Foco/Vista por toque. Viewport central livre.
- MobilePortrait: separador inferior Hierarquia/Inspector/Assets.

## 7. Orientação (A1)

Manifest: `sensorLandscape` em AMBAS as activities +
`configChanges` (nunca recriar). `MainActivity.onCreate/onResume`
reforçam `SCREEN_ORIENTATION_SENSOR_LANDSCAPE` (o onResume ANTIGO
libertava para FULL_SENSOR — voltava a portrait ao regressar do SAF).

## 8. Ficheiros-chave

| Subsistema | Ficheiro |
|---|---|
| Entrada (slots/emulação) | `engine/VPlatform/Source/PlatformSDL3.cpp`, `Include/VPlatform/Platform.hpp` |
| Hook ImGui + política de consumo | `runtime/vygo-editor.cpp` |
| Câmara | `engine/VRuntime/Source/Runtime.cpp`, `engine/VObjects/Source/CameraController.cpp` |
| Picking AABB | `engine/VEditor/Source/Editor.cpp` (provider ligado em `vygo-editor.cpp`) |
| Gizmos | `engine/VEditor/Source/Gizmo.cpp` |
| Profundidade das linhas | `engine/VRenderer/Source/RenderSystem.cpp` |
| SAF/JNI | `android/.../MainActivity.java`, `runtime/android/vygo_android_jni.cpp` |
| Layout mobile | `engine/VEditor/Source/EditorUI.cpp` (`DrawLandscapeMobile`) |
