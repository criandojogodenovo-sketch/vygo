# POLÍTICA DE CI — SEPARAÇÃO ANDROID / WINDOWS / LINUX

Regras do MARCO 9 (obrigatórias nos próximos marcos). Cada plataforma é
um contexto INDEPENDENTE: ferramentas próprias, dependências próprias,
critérios de sucesso próprios, relatório próprio.

## 1. Contextos separados

| Plataforma | Workflow | Job | Runner | Responsável por |
|---|---|---|---|---|
| ANDROID | `android.yml` (+ `android-diagnostic.yml`) | `apk` | ubuntu-latest + NDK 28.1 + SDK 34 | NDK, Gradle, JNI, SDL3 Android, Vulkan Android, SAF, orientação, APK |
| WINDOWS | `build.yml` | `Windows (MSVC)` | windows-latest + MSVC | MSVC, Windows SDK, executáveis .exe, testes Windows |
| LINUX | `build.yml` | `Linux (gcc, lavapipe)` e `Linux (clang, ASan+UBSan)` | ubuntu-latest + lavapipe + xvfb | GCC/Clang, testes completos, E2E com janela real, sanitizers |

## 2. Regras de inferência (o que NUNCA se pode declarar)

1. **Compilação ≠ funcionamento.** O APK que compila/instala/abre não é
   declarado funcional sem os testes específicos (ver
   ANDROID_ACCEPTANCE_TESTS.md).
2. **Nunca usar resultado de uma plataforma como prova de outra.**
   Em particular:
   - Linux PASS ⇒ NADA sobre Android (o lavapipe/desktop não reproduz
     fingerID Android, sensorLandscape, SAF, ANativeWindow).
   - Windows FAIL (dependências) ⇒ NÃO é "a compilação Android falhou".
   - Android PASS ⇒ NADA sobre o desktop (mudanças em código partilhado
     exigem os testes de regressão desktop — regra 4).
3. **Falha transitória de dependências** (ex.: resolução Gradle no
   runner): re-run antes de declarar FAIL; registrar como TRANSIENT.
4. **Alteração Android em código partilhado** (VPlatform, VRuntime,
   VEditor, VRenderer): executar SEMPRE os testes desktop de regressão
   (build.yml) no mesmo push.
5. **Reporte por plataforma**: cada relatório apresenta
   `ANDROID: PASS|FAIL|NOT_RUN`, `WINDOWS: ...`, `LINUX: ...` — nunca
   um "global" que misture plataformas.

## 3. Gates por plataforma (atuais)

### ANDROID (`android.yml`)
- `assembleDebug` real (Gradle, NDK).
- APK validado: `aapt dump badging` (launchable-activity),
  **sensorLandscape** (M9/A1), ABIs arm64-v8a+x86_64,
  DT_NEEDED (liblog/libandroid/libvulkan/libEGL/libGLESv2/libc++_shared),
  símbolos: `SDL_main`, `nativeSetProjectsTree`,
  **`nativeGetFilesRoot`** (M9/A6), string de diagnóstico.
- Artefacto: `vygo-editor-debug-apk` (upload-artifact@v4).
- `android-diagnostic.yml`: arranque em emulador se KVM disponível
  (DEVICE-level, marcado; nunca contado como teste físico).

### WINDOWS (`build.yml` / `Windows (MSVC)`)
- Configuração + compilação MSVC.
- CTest (suítes m1..m9; `m8`/`android9` ambiente-conscientes).
- Estado atual: falha PREEXISTENTE `assets 0xc0000409` (desde antes do
  M6; investigação própria; NÃO regressões do M9).

### LINUX (`build.yml` / dois jobs)
- gcc: compilação + CTest completo + bootstrap headless + editor com
  assets (importa GLB, renderiza, persiste) + editor 3D completo + E2E
  com janela real (xvfb + lavapipe).
- clang: ASan + UBSan (LSAN_OPTIONS=detect_leaks=0 nos executáveis que
  tocam o ICD lavapipe).

## 4. Testes de dispositivo físico

- Sem dispositivo ADB/emulador KVM no ambiente local: os critérios
  físicos são **DEVICE_REQUIRED** (ver ANDROID_ACCEPTANCE_TESTS.md) e o
  relatório final declara-os como PENDENTES com o que falta validar.
- Nunca marcar PASS por compilação; nunca inventar logs de dispositivo.

## 5. Evolução

- Novos testes Android: adicionar a `tests/test_android9.cpp` (lógica
  pura) + gates no `android.yml`; testes físicos na tabela do
  ANDROID_ACCEPTANCE_TESTS.md.
- Alterar esta política exige atualizar este documento no mesmo commit.
