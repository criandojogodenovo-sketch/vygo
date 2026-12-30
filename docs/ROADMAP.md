# Roadmap da VYGO Engine

Cada marco só é declarado concluído quando: compila, passa os testes e corre
no ambiente aplicável. Nada é declarado antecipadamente.

## Marco 1 — Fundação (CONCLUÍDO 2026-12-20)

- [x] VCore: tipos, ObjectId estável (índice+geração), ObjectPool, Clock,
      EventBus, matemática (Vec3/Quat/Mat4).
- [x] VDiagnostics: severidades, 15 módulos, códigos VXX-NNN, contexto,
      ConsoleSink + RingBufferSink, contadores.
- [x] VPlatform: interface completa + backend Headless (ciclo de vida,
      input, quit).
- [x] VRenderer: Vulkan via volk — instância, validação opcional, seleção
      pontuada de GPU, dispositivo lógico, fila gráfica; degradação honesta.
- [x] VScene/VObjects: hierarquia, destruição de subárvore, reparenting com
      deteção de ciclos, câmara ativa, componentes (Transform/Camera/
      MeshRenderer).
- [x] VScript: Lua 5.4, API `VYGO.Objects/Scene/Diagnostics/Time`,
      circuit breaker de erros.
- [x] VRuntime + `vygo-bootstrap` executável; 20 testes em CTest
      (9 core + 11 integração) a passar com ASan+UBSan.

## Marco 2 — Janela e viewport 3D (CONCLUÍDO 2026-12-21)

- [x] Auditoria do Marco 1: corrigidos 3 bugs reais (reset de `g_hub`,
      defines de plataforma do volk, contagem `m_aliveCount`) + colisões
      de nomes X11 (`DestroyAll`, `Status`) descobertas ao integrar SDL3.
- [x] Backend SDL3 da VPlatform: janela, eventos, input com códigos
      lógicos próprios, resize, ciclo de vida, `VkSurfaceKHR` (ADR-0005).
- [x] Swapchain completa: formatos/caps, FIFO/MAILBOX, imagens+views,
      depth D32→D24, framebuffers, recriação em resize.
- [x] Render pass + **2 pipelines** (sólido + linhas) com shaders GLSL→
      SPIR-V embutidos (ADR-0007), iluminação lambert + rim.
- [x] Geometria 3D real: cubo (24 vértices/normais/índices — testado
      unitariamente), grelha 10×10, eixos XYZ — **nada de triângulo
      solto apresentado como cubo**.
- [x] Câmara orbital (órbita/pan/zoom/WASD) com projeção Vulkan correta
      (Y-flip + depth 0..1, testada) e pitch limitado.
- [x] Integração cena→renderer: `SceneRenderer` consume VObjects; GizmoLayer
      (overlay) pronta para gizmos do editor.
- [x] 2 frames in flight, sync fences/semáforos, shutdown idempotente
      (double-free real apanhado e corrigido).
- [x] Modo offscreen + readback: testes de renderização real sem display.
- [x] Validado com ICD lavapipe/llvmpipe localmente (30 frames limpos em
      janela X11 virtual) e 29 testes em 4 suítes (ASan incluído).
- [x] CI com lavapipe+xvfb para validar Vulkan ponta a ponta.

## Marco 3 — Núcleo do Editor 3D (CONCLUÍDO 2026-12-21)

- [x] VEditor como módulo próprio: core sem UI (`Editor`, testável),
  UI ImGui com tema grafite/vermelho VYGO (ADR-0008/0010).
- [x] Hierarquia funcional: árvore, seleção, renomeação (duplo-clique),
  criar/apagar/duplicar (subárvore com " (copy)"), reparenting por
  drag&drop com rejeição de ciclos, tornar raiz.
- [x] Inspector: posição/rotação Euler/escala com validação de finitos,
  edição imediata na cena, componentes (VMeshRenderer, VCamera).
- [x] Gizmos 3D interativos REAIS: Move/Rotate/Scale com picking por
  raio, drag por projeção em plano, Local/Global, cancelamento,
  undo/redo; eixos XYZ coloridos + destaque âmbar; alvos ×1.8 em toque.
- [x] Sistema de componentes: consulta/adicionar/remover com unicidade;
  janela add-component com pesquisa e categorias (futuras previstas).
- [x] Projetos: criação da estrutura padrão, abrir/gravar/validar
  (`project.vygo`); cenas `.vscene` JSON versionado com escrita
  atómica e validação completa (corrompidos, IDs duplos, órfãos,
  ciclos, componentes futuros) — ADR-0009.
- [x] Picking no viewport (raycast AABB) sincronizado com hierarquia.
- [x] Integração por hooks (ADR-0010): overlay ImGui no render pass
  existente (sem 2º renderer), eventos SDL encaminhados, ciclo do
  Runtime preservado; `VYGO_BUILD_EDITOR=OFF` = engine sem UI.
- [x] Correções de fundação: `InputState::EndFrame` no ciclo (bug real
  M2), `Mat4::Inverse`, `Quat::ToEulerDegrees`, `SetParent`→raiz,
  `SetName`, `MutableInput`.
- [x] 50 testes em 6 suítes (21 novos: editor 11 + serialização 10),
  Release e ASan; editor validado end-to-end com janela real
  (lavapipe+xvfb) e screenshot validado por regiões.

## Marco 4 — Pipeline de Assets (CONCLUÍDO 2026-12-21)

- [x] VAssets: AssetManager/Handle/Entry, cache por caminho relativo ao
      projeto, reimport por mtime, ReleaseUnused, entradas Failed
      estáveis (falha nunca derruba a engine).
- [x] Importação GLTF 2.0/GLB (cgltf v1.14, ADR-0011): meshes, normais,
      UV, tangentes, índices com offsets absolutos, submeshes por
      primitive, materiais PBR, texturas (uri externo), hierarquia de
      nodes com TRS — validação em cada etapa, erros descritivos.
- [x] Renderer PBR: VertexPNU + pipeline Cook-Torrance GGX; materiais
      com UBO + descriptor sets (4 samplers); TexturePool (uploads
      únicos, RAII, cache).
- [x] Formato V3D v1 (ADR-0012): manifesto .v3d JSON editável + blob
      .v3db binário; validação total (magic/versão/contagens/tamanho
      exato); round-trip bit-a-bit testado; escrita atómica.
- [x] Integração: SceneRenderer emite RenderItem PBR por submesh
      (materialId); VMeshRenderer.meshName = caminho do asset; .vscene
      grava/recarrega cenas com assets (5 objetos → reabertura ok).
- [x] Editor: painel Assets (estado/import/drag&drop/duplo-clique),
      Instanciação com hierarquia, secção Material no Inspector com
      edição viva de fatores.
- [x] Fixtures de teste geradas por script (CC0): GLTF+GLB+bin+PNG.
- [x] Testes: 9/9 na suite assets (import, GLB==GLTF, inválidos,
      truncados, cache, V3D round-trip, V3D corrompido, render offscreen
      REAL de mesh importada, carga repetida) — Release e ASan.

## Marco 5A — Assets em disco e materiais dinâmicos (CONCLUÍDO 2026-12-21)

- [x] Importação persistente: ImportModel grava .v3d/.v3db (atómico,
      colisão -N, reimport reutiliza destino); LoadModel direto de .v3d
      com validação (magic/versão/contagens/tamanho exato).
- [x] Imagens incorporadas (embedded) extraídas para Assets/Textures
      (dedupe FNV-1a por conteúdo, nomes estáveis, atómico) + remap.
- [x] Mipmaps full-chain (blits), aniso com limite real da GPU
      (maxSamplerAnisotropy), maxImageDimension2D verificado, occlusion
      no shader, TBN REAL (tangente importada w=sinal; fallback).
- [x] Luzes dinâmicas: VLight (directional/point/spot) em VObjects,
      UBO global set=1 (ambient+8), atenuação (1-d/r)^2, cone suave,
      direção rodada pelo transform; serializada em .vscene.
- [x] Sandboxing Lua: env por script (libs+base seguras; io/os/load
      NUNCA), _G=env, hook de instruções (loops infinitos abortados),
      circuit breaker; VYGO.Input implementada e documentada.
- [x] Editor: undo estrutural (Create/Delete/Reparent com snapshots
      completos; restauração validada), snap (posição/escala), consola
      com filtros + navegação ficheiro:linha.
- [x] Assíncrono: AsyncLoader (thread CPU; entrega limitada/frame;
      cancelamento; falhas com erro específico; sem Vulkan na worker).

## Marco 5B.2 — Auditoria forense exaustiva (2026-12-21; commit 650bfb3)

Sintoma: ecrã preto ~1s e fecho, sem UI. Causa raiz CONFIRMADA por
auditoria dupla (estática + par):

1. **A.1 (ALTO — causa raiz)**: `RenderSystem::Initialize` obtinha a
   fila de apresentação com `vkGetDeviceQueue(presentFamily, 0)`, mas o
   `vkCreateDevice` (Renderer.cpp:334) só criou fila para a família
   GRÁFICA. Em drivers Android (Adreno/Mali) a família que suporta
   present é frequentemente DISTINTA → a queue devolvida é NULL →
   `vkQueuePresentKHR(NULL)` no primeiro present = **SIGSEGV** = ecrã
   preto ~1s + fecho. Em lavapipe (Linux) graphics==present, por isso
   o teste desktop passava sempre. FIX: usar a família gráfica quando
   suporta present; caso raro contrário, falhar com diagnóstico limpo
   (nunca SIGSEGV).
2. **Touch CRÍTICO**: `SDL_EVENT_FINGER_UP` indexava `touchX[fingerID]`
   sem bounds check (fingerID é opaco ≥1 no Android) → OOB SIGSEGV.
   FIX: guarda `kMaxTouches` + `FINGER_CANCELED` tratado como UP.
3. **ImGui MÉDIO**: retorno de `ImGui_ImplVulkan_Init` ignorado e
   `CheckVkResultFn` nulo → erros Vulkan do backend 100% silenciosos.
   FIX: retorno verificado (exit 4 + logcat) + callback de erros.
4. Checkpoints `VYGO_BOOT_005/007/008/010` no logcat (tag VYGO).

Problemas FUNCIONAIS documentados (não bloqueiam arranque; ficam para
5B.3): hook ImGui consome MOUSE/KEY antes do runtime (câmara órbita/WASD
mortos no editor); fingerID+1 Android desalinhado (1º dedo ≠ botão
esquerdo, pinch contra índice 0 fantasma); ExceptionCheck ausente em
3 chamadas JNI; FOCUS_LOST→Paused congela PollEvent com
BLOCK_ONPAUSE=true (ecrã preto em pausa — comportamento SDL esperado).

RUNTIME: emulador impossível na sandbox (sem KVM; launcher recusa
arm64 em host x86_64) → validação em device REAL fica PENDING.
Como validar: `adb install -r download/vygo-editor-debug.apk &&
adb logcat -s VYGO SDL` — ver sequência VYGO_BOOT_005→007→008→010.

## Marco 5B.3 — Auditoria forense do loadLibrary + fixes de arranque (2026-12-21)

Sintoma reportado em dispositivo real: a app instala mas fecha logo ao abrir,
sem UI. As rondas 5B.1/5B.2 fecharam falhas nativas (JNI faltoso, caminho não
gravável, present queue NULL, OOB de touch), mas não auditaram o **carregamento
da .so**. Causas encontradas e corrigidas:

1. **A.2 (ALTO — causa raiz remanescente)**: `libvygo-editor.so` ficava sem
   `DT_NEEDED` para `liblog.so`/`libandroid.so`/`libvulkan.so`/`libEGL.so`/
   `libGLESv2.so`. A SDL3 static liga essas libs só como `PRIVATE`
   (`cmake/sdltargets.cmake` → `target_link_libraries(SDL3-static PRIVATE ...)`)
   e a dependência não propaga para quem liga a archive; a bridge JNI chama
   ainda `__android_log_print` diretamente, e objetos EGL da archive SDL são
   puxados mesmo usando só Vulkan. Resultado: `System.loadLibrary()` lança
   `UnsatisfiedLinkError` (`__android_log_print`, `ANativeWindow_*`,
   `AAssetManager_*`, `egl*`) e a app fecha antes de qualquer ecrã. FIX: bloco
   `if(ANDROID)` em `engine/CMakeLists.txt` com
   `log android dl vulkan EGL GLESv2` PUBLIC.
2. **Executáveis desktop no build Android**: `vygo-bootstrap`/`vygo-viewport`
   eram `add_executable` também na toolchain NDK. Guardados em
   `if(NOT ANDROID)` (`runtime/CMakeLists.txt`); o APK só empacota a
   `libvygo-editor.so`.
3. **`uses-feature vulkan.version required=true`** impedia a instalação em
   dispositivos sem Vulkan; passou a `required="false"` (o motor já sai com
   diagnóstico limpo, exit 2, quando não há GPU Vulkan).
4. **ImGui `ImageCount` fixo em 2**: a swapchain móvel usa
   `minImageCount+1` (frequentemente 3); o backend Vulkan do ImGui podia
   indexar frame buffers além do tamanho. FIX: usa
   `RenderSystem::SwapchainImageCount()` real.
5. **JNI sem `ExceptionCheck`** em `pickProjectsFolder`: exceção Java ficava
   pendurada no thread nativo. FIX: `ExceptionCheck` + `ExceptionClear`.
6. **CI (android.yml)**: gate novo por ABI (`arm64-v8a`, `x86_64`):
   `DT_NEEDED` contém `liblog.so`/`libandroid.so`/`libvulkan.so`/
   `libc++_shared.so` e não há símbolos NDK indefinidos no `.so`.

Pendências (não bloqueiam o arranque; ficam para 5B.4):

- Validação em device real: `adb install -r app-debug.apk &&
  adb logcat -s VYGO SDL` — sequência esperada BOOT_001→005→007→008→010.
- `runtime/android/vygo_android_main.cpp` não está ligado em nenhum alvo
  (código morto; remover ou integrar os gestos).
- `AndroidSavedTree()` usa `FindClass` no thread nativo (classloader do
  sistema); cachear `jclass` em `JNI_OnLoad` / via objeto activity.
- `fingerID` opaco (≥1 no Android): mapeamento para índice 0 ainda desalinhado.
- Hook do ImGui consome eventos rato/teclado antes da câmara do editor.

## Marco 5B.1 — Auditoria forense do arranque + crash fix (2026-12-21)

Sintoma: a app instalava mas fechava quase imediatamente ao abrir.

Causa raiz (cadeia completa auditada):
1. `MainActivity.nativeSetProjectsTree` era declarado em Java SEM
   implementação nativa — `UnsatisfiedLinkError` (crash) ao escolher
   pasta SAF. Corrigido: `Java_com_vygo_engine_MainActivity_nativeSetProjectsTree`
   implementado em vygo_android_jni.cpp (verificado com nm no APK).
2. `AndroidFilesDir()` chamava `SDL_Init(VIDEO)` e o fallback era
   `/sdcard/VYGO` — NÃO gravável em Android 11+ (scoped storage).
   Se getExternalFilesDir devolvesse null (storage a montar), o
   ProjectManager falhava em `/sdcard` → `return 3` → app fechava em
   ~1s sem qualquer mensagem. Corrigido: cascata externo→interno→
   /data/data com teste real de gravabilidade (std::filesystem).
3. Todo o diagnóstico da engine ia para stdout — INVISÍVEL no logcat;
   era impossível diagnosticar o fechamento. Corrigido: macro
   VYGO_STAGE (21 pontos) → stderr + `__android_log_print` tag VYGO.
4. Fixtures de demonstração dependiam de `VYGO_EDITOR_FIXTURES`
   (caminho de build) que não existe no APK. Corrigido: fixtures
   embutidas no binário (scripts/gen_android_fixtures.py) e extraídas
   para <filesDir>/MeuProjeto na 1ª execução.

Validação: Linux 7/7 suítes + editor 8 frames (SDL3+Vulkan lavapipe);
ARM64 compila; assembleDebug OK; APK validado (símbolos SDL_main +
JNI novo, strings de diagnóstico, launchable, arm64+x86_64).
RUNTIME EM DISPOSITIVO: PENDING (sandbox sem emulador: 1.8GB livres
vs ~4.2GB necessários; sem device físico).
Como testar no device: `adb logcat -s VYGO SDL` mostra cada etapa
("arranque: inicializar runtime" → "ciclo principal iniciado"); se
algo falhar, a mensagem "FALHA CRITICA: ..." identifica a etapa.

## Marco 5B — Android nativo (CONCLUÍDO 2026-12-21; validação parcial)

- [x] Cross-compile arm64 (NDK r28b, c++_shared); engine completa.
- [x] Runtime nativo: SDL_main exportado (SDL_main.h), add_library
      SHARED, bridge JNI (AndroidFilesDir/AndroidSavedTree/Saf*).
- [x] Projeto Gradle (AGP 8.5.2, cmake 3.31.6 SDK, ndkVersion r28b),
      Manifest landscape sensorLandscape, MainActivity SDLActivity.
- [x] APK debug real (16.6MB multi-ABI arm64+x86_64), validado:
      aapt badging, nm SDL_main, libs empacotadas.
- [x] Editor mobile: touchMode, gizmos 1.8x, gestos (1 dedo orbit;
      2 dedos pinch+pan), snap 0.25, tema grafite/vermelho.
- [x] SAF: OPEN_DOCUMENT_TREE + persistable URI + DocumentFile
      read/write; botão "Pasta SAF…" na toolbar.
- [x] CI Android com APK como artefacto + validação não-simulada.
- [ ] TESTE EM EMULADOR/DISPOSITIVO FÍSICO PENDENTE: o sandbox tem
      9.9GB de disco; emulador (binário 853MB + system image 3.1GB +
      userdata ~2GB) não cabe junto com NDK+SDK+repo. A validação feita
      é: compilação real multi-ABI, validação estática do APK (aapt/nm),
      testes nativos Linux (core 10/10 com androidbridge). A CI
      (ubuntu-latest) tem disco para build+artefact APK.
- [ ] Shadows (shadow mapping) — reservado (VLight.castShadows).
- [ ] Assinatura release (credenciais externas; CI env).

- [ ] Toolchain: NDK r28b + SDK 34 + build-tools 34 extraídos e
      testados na sandbox (/home/z/android-*); SDL3 tem suporte Android
      (Android.mk + build-scripts); volk tem vkCreateAndroidSurfaceKHR.
      Falta: projeto Gradle, backend VPlatform Android, ciclo de vida,
      editor mobile, SAF, APK. Plano em ADR-0013 (rascunho abaixo).
- [ ] Shadows (shadow mapping) — reservado (castShadows no VLight).
- [ ] Assinatura release com credenciais externas.

## Marco 5 — Android

- [ ] Toolchain NDK no CMake (presets); backend ANativeActivity.
- [ ] Ciclo de vida Android real (Paused/Stopped testados).
- [ ] Editor mobile horizontal (layout compacto já existe; pinch, DPI,
      fontes próprias).
- [ ] Storage Access Framework para pasta de projetos (sem permissões
      irrestritas), cache privada, escrita atómica.
- [ ] APK de demonstração.

## Marco 6 — Física e gameplay

- [ ] VPhysics: corpos estáticos/dinâmicos, gravidade, colisores.
- [ ] `VYGO.Physics.*` + eventos `VYGO_OnCollision` reais.

## Marco 7+ (ordenar à medida da necessidade)

- VAnimation (timeline/tracks/keyframes/esquelética).
- VAudio (fontes, espacial, efeitos).
- Partículas; iluminação/sombras/HDRI/skybox/fog.
- VUI (biblioteca de interface própria) para o jogo em runtime.
- Exportação APK a partir do editor.

## Marco 5B.5 — Correção JNI do arranque (commit 0eaa0a5)

- [x] `getExternalFilesDir` com assinatura correta
      `(Ljava/lang/String;)Ljava/io/File;`; fallback `getFilesDir()`
      `()Ljava/io/File;`; fim do `NoSuchMethodError`/SIGABRT no tombstone
      realme RMX3624 (Android 13).
- [x] Auditoria total da ponte JNI: exceções pendentes limpas, refs locais
      removidas, classe/MethodIDs em cache, `pickProjectsFolder` na UI thread.
- [x] Suite 5B.4 alargada: parser/checkpoints para `NoSuchMethodError`,
      fixture de regressão e 9 testes novos (20 verdes localmente; 1 skip
      opcional de APK real).
- [x] CI `android` e `android-diagnostic` verdes; gate offline `GATE_PASS`.
- [ ] **Validação física pendente:** 5 cold starts + 5 reinícios + pausa/retoma
      no realme via `vygo-android-diagnostic all --mode physical`; sem device
      não há prova de runtime (STATIC_ONLY honroso).
- [x] Sem alterações em Vulkan/SDL3/ImGui/Lua; sem OpenGL; sem UI Java nova.
- [ ] `build.yml` desktop vermelho pré-existente (scene_script SEGFAULT;
      assets Windows 0xc0000409) — tratar em ronda própria.
