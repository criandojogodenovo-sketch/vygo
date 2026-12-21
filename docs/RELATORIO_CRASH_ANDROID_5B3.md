# Relatório forense — Android fecha ao abrir (Marco 5B.3)

Data: 2026-12-21 · Repo: `criandojogodenovo-sketch/vygo` · HEAD anterior: `60756b3`

## 1. Sintoma

A app instala, mas ao tocar no ícone fecha imediatamente, sem chegar à UI
(ecrã preto ~1 s ou fecho direto). As rondas anteriores (5B.1, 5B.2) já
resolveram falhas nativas conhecidas; esta auditoria incidiu no **ponto que
nunca tinha sido testado num dispositivo real**: o carregamento da
biblioteca nativa (`System.loadLibrary`) e as dependências NDK da `.so`.

## 2. Método

Auditoria estática completa da cadeia
`Manifest → MainActivity → SDLActivity.loadLibraries → libvygo-editor.so →
SDL_main → Runtime → Vulkan → ImGui`, com:

- leitura direta dos `CMakeLists.txt` raiz, `engine/`, `runtime/` e da
  SDL3 vendorizada (`third_party/sdl3/cmake/sdltargets.cmake`);
- verificação dos símbolos NDK referidos pelos objetos da SDL e pela bridge
  JNI própria;
- compilação desktop de validação (CMake + alvo `vygo-editor`) para garantir
  que as correções não regressam o Linux/Windows.

Não há emulador nem dispositivo nesta sandbox, por isso a confirmação final
tem de ser feita com `adb logcat` (secção 6).

## 3. Causa raiz principal (alta confiança) — A.2

### Problema

`libvygo-editor.so` ficava **sem entradas `DT_NEEDED`** para as bibliotecas
do NDK de que precisa:

| Símbolo em falta | Biblioteca NDK | Onde é usado |
|---|---|---|
| `__android_log_print` | `liblog.so` | `runtime/android/vygo_android_jni.cpp` + núcleo SDL Android |
| `ANativeWindow_*`, `AAssetManager_*` | `libandroid.so` | `SDL_androidvideo.c`, `SDL_androidvulkan.c`, filesystem Android |
| `dlopen`/`dlsym` | `libdl.so` | volk (loader Vulkan) + SDL |
| `vkGetInstanceProcAddr` etc. | `libvulkan.so` | volk (além do `dlopen`) |
| `egl*` | `libEGL.so`, `libGLESv2.so` | objetos EGL da archive SDL (puxados mesmo usando só Vulkan) |

Porquê acontece: a SDL3 é compilada **estática** (`SDL_STATIC ON`). As suas
dependências Android são ligadas como **PRIVATE** em
`third_party/sdl3/cmake/sdltargets.cmake`
(`target_link_libraries(SDL3-static PRIVATE ...)`), e dependências PRIVATE de
uma archive estática **não propagam** para o consumidor final. O projeto VYGO
não ligava essas libs em lado nenhum. Resultado no dispositivo:

1. `SDLActivity.loadLibraries()` → `System.loadLibrary("vygo-editor")`;
2. o linker do Android tenta resolver os símbolos fortes acima e não os
   encontra nas dependências da `.so`;
3. `UnsatisfiedLinkError` → a activity fecha antes de correr `SDL_main`
   (em alguns aparelhos surge o diálogo "SDL Error" e depois o fecho).

As validações anteriores do CI (`nm -D | grep SDL_main`, strings, `aapt
badging`) não detetam isto porque não inspecionam `DT_NEEDED` nem símbolos
indefinidos — por isso o APK "passava" mas nunca tinha sido aberto num
telefone.

### Correção aplicada

`engine/CMakeLists.txt` — bloco novo exclusivo para Android:

```cmake
if(ANDROID)
    find_library(VYGO_NDK_LOG_LIB     log)
    find_library(VYGO_NDK_ANDROID_LIB android)
    find_library(VYGO_NDK_DL_LIB      dl)
    find_library(VYGO_NDK_VULKAN_LIB  vulkan)
    find_library(VYGO_NDK_EGL_LIB     EGL)
    find_library(VYGO_NDK_GLES2_LIB   GLESv2)
    target_link_libraries(vygo_engine PUBLIC
        ${VYGO_NDK_LOG_LIB} ${VYGO_NDK_ANDROID_LIB}
        ${VYGO_NDK_DL_LIB}  ${VYGO_NDK_VULKAN_LIB}
        ${VYGO_NDK_EGL_LIB} ${VYGO_NDK_GLES2_LIB})
endif()
```

Como `vygo_engine` é `PUBLIC` em relação ao alvo `vygo-editor`, estas
bibliotecas entram no `DT_NEEDED` da `libvygo-editor.so`.

## 4. Outras correções aplicadas nesta ronda

| # | Ficheiro | Problema | Correção |
|---|---|---|---|
| 4.1 | `runtime/CMakeLists.txt` | `vygo-bootstrap` e `vygo-viewport` eram `add_executable` também na toolchain NDK; puxam símbolos Android desnecessários | envolvidos em `if(NOT ANDROID)`; o APK só gera `libvygo-editor.so` |
| 4.2 | `AndroidManifest.xml` | `android.hardware.vulkan.version` com `required="true"` impedia instalação em aparelhos sem Vulkan | passado a `required="false"`; sem Vulkan a app sai com mensagem clara (exit 2) em vez de não instalar |
| 4.3 | `RenderSystem.hpp` + `vygo-editor.cpp` | ImGui `ImageCount` fixo em 2; swapchain móvel usa `minImageCount+1` (frequentemente 3) → potencial indexação fora dos frame buffers do backend | usa `RenderSystem::SwapchainImageCount()` real |
| 4.4 | `vygo_android_jni.cpp` | `pickProjectsFolder` não limpava exceção Java no thread nativo | `ExceptionCheck` + `ExceptionClear` |
| 4.5 | `.github/workflows/android.yml` | CI só via `SDL_main`/strings; não detetava a A.2 | gate por ABI (`arm64-v8a`, `x86_64`): `DT_NEEDED` tem de conter `liblog`, `libandroid`, `libvulkan`, `libEGL`, `libGLESv2`, `libc++_shared`; nenhum símbolo NDK forte indefinido |
| 4.6 | `docs/ROADMAP.md` | Registo 5B.3 das causas e pendências | secção nova no ROADMAP |

## 5. O que já estava corrigido (não voltar a mexer)

- JNI `nativeSetProjectsTree` implementado (5B.1);
- `AndroidFilesDir()` com cascata gravável `external → internal → /data/data`
  (fim do `/sdcard` não gravável em scoped storage);
- checkpoints `VYGO_BOOT_001/005/007/008/010` e saídas claras `FALHA CRITICA`;
- present queue nula na 1ª frame em GPUs com famílias gráfica/apresentação
  distintas (5B.2, `RenderSystem::Initialize`);
- `SDL_EVENT_FINGER_UP` com guarda `kMaxTouches` (5B.2);
- `ImGui_ImplVulkan_Init` com retorno verificado e callback de erros VkResult.

## 6. Validação no dispositivo (obrigatória após rebuild)

```bash
cd android
./gradlew assembleDebug --no-daemon

# instalar no aparelho com depuração USB ligada
adb install -r app/build/outputs/apk/debug/app-debug.apk

# apagar logs antigos e abrir a app manualmente
adb logcat -c
adb logcat -s VYGO SDL AndroidRuntime:E
```

Sequência esperada no `logcat` (tag `VYGO`):

```
VYGO_BOOT_001 SDL_main: arranque VYGO Editor
VYGO_BOOT_005 Inicializar runtime (SDL3+Vulkan)
VYGO_BOOT_007 Vulkan ativo: render system pronto
VYGO_BOOT_008 ImGui Vulkan pronto
VYGO_BOOT_010 ciclo principal iniciado
```

Se ainda fechar, a última linha `FALHA CRITICA` identifica a etapa e o
código de saída:

- `return 1` — `runtime.Initialize()` falhou (SDL/Vulkan);
- `return 2` — sem Vulkan/surface no dispositivo;
- `return 3` — não foi possível criar a pasta do projeto (permissões);
- `return 4` — `ImGui_ImplVulkan_Init()` falhou.

Procurar também `UnsatisfiedLinkError` / `cannot locate symbol` em
`AndroidRuntime:E`: se aparecer, partilhar o nome do símbolo.

## 7. Pendências conhecidas (não bloqueiam o arranque)

1. `runtime/android/vygo_android_main.cpp` não está ligado a nenhum alvo
   (código morto) — remover ou integrar os gestos;
2. `AndroidSavedTree()` usa `FindClass` no thread nativo (classloader do
   sistema); cachear `jclass` em `JNI_OnLoad`;
3. `fingerID` do SDL no Android é opaco (≥1); o mapeamento para o dedo 0
   ainda pode estar desalinhado nos gestos;
4. o hook do ImGui consome eventos rato/teclado antes da câmara do editor;
5. ciclo de vida pausado/superfície perdida ainda sem tratamento fino
   (documentado no ROADMAP 5B.2).

## 8. Nota de segurança

O token de acesso pessoal do GitHub foi partilhado em texto simples nesta
conversa. Recomenda-se revogá-lo em
GitHub → Settings → Developer settings → Personal access tokens e gerar um
novo; as correções acima não contêm credenciais.
