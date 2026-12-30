# Instruções de Compilação — VYGO Engine

## Requisitos

- CMake ≥ 3.24
- Compilador C++20 (GCC ≥ 11, Clang ≥ 14, MSVC 2022)
- Linux: X11 dev headers (`libx11-dev`) para o backend SDL3
- (Opcional) Vulkan loader instalado — sem ele a engine corre headless
  e reporta `VRT-007`

Dependências vendorizadas em `third_party/` (Lua 5.4.7, volk,
Vulkan-Headers, SDL3 3.2.20) — **nada a instalar**.

## Linux

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"
```

### Testes (4 suítes, 29 testes)

```bash
cd build && ctest --output-on-failure
```

Nota: `render_offscreen` valida renderização real e **auto-ignora** sem
ICD Vulkan. Para o validar localmente com GPU de software:

```bash
# Debian/Ubuntu: apt install mesa-vulkan-drivers
ctest -R render_offscreen --output-on-failure
```

### Executar

```bash
# viewport 3D (janela; requer Vulkan + display)
./build/runtime/vygo-viewport

# viewport em CI / sem display (xvfb)
xvfb-run -a ./build/runtime/vygo-viewport --frames 30

# runtime headless com script Lua
./build/runtime/vygo-bootstrap --frames 120 --script scripts/main.lua
```

Controlos do viewport: arrastar esq = orbitar · dir/meio/shift+esq = pan ·
roda = zoom · WASD+QE = mover alvo.

### Sem GPU

A engine arranca na mesma (headless de renderização) e reporta
`VRT-007 Vulkan indisponivel` — os restantes sistemas (cena, scripts)
continuam operacionais.

## Windows (MSVC)

```powershell
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release -j
cd build; ctest -C Release --output-on-failure
.\build\runtime\Release\vygo-viewport.exe
```

## Shaders

Fontes em `assets/shaders/src/` (GLSL, `#version 450`). Os SPIR-V estão
embutidos como headers gerados — para recompilar após editar:

```bash
bash scripts/compile_shaders.sh glslang   # ou caminho do binário
```

Os headers gerados são commitados (ADR-0007); o build comum não precisa
de compilador de shaders.

## Sanitizers (desenvolvimento)

```bash
cmake -B build-asan -DCMAKE_BUILD_TYPE=Debug -DVYGO_ENABLE_ASAN=ON
cmake --build build-asan -j && cd build-asan && ctest
```

Nota: o ASan reporta ~50 bytes de fuga **dentro da libX11** (caches de
XOpenDisplay) no caminho com janela — conhecida da biblioteca, não do
código VYGO (ADR-0005).

## Android (marco futuro)

Backend ANativeActivity chega no Marco 4 (ROADMAP.md). Não existe build
Android funcional ainda.

## Estrutura de build

| Alvo | Descrição |
|---|---|
| `vygo_engine` | biblioteca estática (todos os módulos) |
| `vygo-bootstrap` | app headless + Lua |
| `vygo-viewport` | app de viewport 3D com câmara |
| `vygo-example-minimal` | exemplo com script próprio |
| `vygo_test_*` | 4 suítes CTest (core, scene_script, renderer, render_offscreen) |


## Android (Marco 5B — real)

Pré-requisitos: NDK r28b, SDK (platform 34, build-tools 34.0.0,
cmake 3.31.6), JDK 21 completo (java+javac+jlink), Gradle 8.9 (wrapper).

```bash
# 1) toolchain (uma vez)
sdkmanager "platform-tools" "platforms;android-34" "build-tools;34.0.0" \
           "cmake;3.31.6" "system-images;android-34;default;x86_64"
echo "sdk.dir=$ANDROID_HOME" > android/local.properties

# 2) APK debug (compila nativo via CMake + empacota .so)
cd android && ./gradlew assembleDebug
# saída: android/app/build/outputs/apk/debug/app-debug.apk

# 3) instalar ( dispositivo/emulador )
adb install -r app/build/outputs/apk/debug/app-debug.apk

# 4) ver logs da engine (5B.1: cada etapa do arranque)
adb logcat -s VYGO SDL
# sequência saudável: "arranque: inicializar runtime" → "Vulkan ativo"
# → "projeto criado" → "ciclo principal iniciado"

Cross-compile nativo sem Gradle (biblioteca + engine para arm64):
```bash
cmake -S . -B build-android \
  -DCMAKE_TOOLCHAIN_FILE=$ANDROID_NDK_ROOT/build/cmake/android.toolchain.cmake \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-24 \
  -DANDROID_STL=c++_shared -DCMAKE_BUILD_TYPE=Release \
  -DVYGO_BUILD_TESTS=OFF -DVYGO_BUILD_EXAMPLES=OFF -DVYGO_BUILD_EDITOR=ON
cmake --build build-android --target vygo-editor   # libvygo-editor.so
```

Release assinado: gerar keystore fora do repo e
`./gradlew assembleRelease` com `signingConfigs` via variáveis de ambiente
(credenciais nunca no repositório — ver FASE 6/ADRs).
