# Marco 5B.6 — Relatório técnico Runtime/Vulkan Android (RMX3624)

- Data: 2026-12-21 (UTC)
- Repositório: `https://github.com/criandojogodenovo-sketch/vygo.git`
- HEAD final: `fa49b6093d0aeb5b86f5c91952ad677eaaaa7c5a`; código funcional em `a37f33a8005a5cd6c552124aab95dcad0b4095fe`; commits de documentação não alteram binário.
- Workflows Android do HEAD final:
  - `android`: <https://github.com/criandojogodenovo-sketch/vygo/actions/runs/50905846313> — **success**
  - `android-diagnostic`: <https://github.com/criandojogodenovo-sketch/vygo/actions/runs/50905846261> — **success**
  - `build`: <https://github.com/criandojogodenovo-sketch/vygo/actions/runs/50905846346> — **failure pré-existente desktop** (não bloqueia o APK Android)
- APK debug final do workflow `android`: artifact `17484275677`; SHA-256 local do `app-debug.apk`:
  `758b304416d3684ef53bec0e0d22ba7c3bda70fb82465a0fe62f588ffc4db140`
- Tamanho do APK: 16 626 243 bytes; ABIs: `arm64-v8a`, `x86_64`.

> **Limite de honestidade:** o APK foi compilado e passou o gate estático/CI Android, mas **não foi executado no Realme RMX3624 nesta máquina**. Não existe dispositivo ADB ligado nem emulador KVM utilizável; os 13 testes de runtime permaneceram `SKIPPED/STATIC_ONLY`. Portanto, este relatório prova compilação, gate estático e instrumentação; **não prova o primeiro frame físico**.

## 1. Resumo do estado

### 1.1 O que ficou concluído

1. O logger antigo de etapa enviava a string de formato cru para `AndroidLog`, pelo que `%s` e `%d` apareciam literais no `logcat`. Foi substituído por `VYGOStagePrint`, uma função variável que usa `vsnprintf` antes de escrever em `stderr` e no `logcat` (tag `VYGO`).
2. `Runtime::Initialize()` passou a registar os checkpoints `RT-01`…`RT-07` com o estado real de diagnóstico, plataforma, Vulkan, cena, Lua e render system.
3. SDL3 passou a registar `SDL_Init(SDL_INIT_VIDEO)`, `SDL_CreateWindow`, dimensão da janela e `SDL_Vulkan_CreateSurface`, com `SDL_GetError()` em cada falha.
4. O backend Vulkan passou a registar `volkInitialize`, criação de instância, enumeração de GPUs, GPU selecionada, extensão swapchain e `vkCreateDevice`, com `VkResult` numérico e `VkResultToString(r)`.
5. A instância passa a tentar primeiro `VK_API_VERSION_1_1` e, se o driver não aceitar, cai para `VK_API_VERSION_1_0`. Não são pedidas extensões/features obrigatórias de Vulkan 1.2 ou 1.3.
6. Os caminhos de falha dos exits 1, 2, 3 e 4 mostram `SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, ...)` em Android com o resumo de diagnóstico, em vez de encerramento silencioso.
7. Foram adicionados marcadores do primeiro submit (`VYGO_BOOT_012`) e do primeiro present (`VYGO_BOOT_011`), integrados na suíte forense 5B.4.
8. A correção JNI de 5B.5 (`getExternalFilesDir(String)` e fallback `getFilesDir()`) foi preservada sem regressão.

### 1.2 O que continua pendente

A causa funcional final no RMX3624 **ainda não está demonstrada por logcat físico**. No código atual, a mensagem do utilizador `FALHA CRITICA: runtime.Initialize()` corresponde ao `exit 1`, que só é devolvido quando `IPlatform::Initialize()` falha; nesse caminho, `PlatformSDL3::InitWindow` é onde `SDL_Init(SDL_INIT_VIDEO)` ou `SDL_CreateWindow` podem falhar. A análise estática não substitui o `SDL_GetError()` registado no dispositivo.

Caminhos possíveis agora distinguíveis no logcat:

| Exit | Caminho | Evidência que o dispositivo deve mostrar |
|---:|---|---|
| 1 | `Runtime::Initialize()` → plataforma SDL3 | `RT-02`, `SDL_Init falhou: ...` ou `SDL_CreateWindow falhou: SDL_GetError="..."` |
| 2 | Runtime OK, mas sem render system/device/surface | `RT-04b ...`, `vkCreate... VkResult=...`, notas do renderer |
| 3 | Pasta de projeto inválida/não gravável | Caminho e `pe.message` na caixa/`logcat` |
| 4 | `ImGui_ImplVulkan_Init` falhou | Nome do device + resumo dos diagnósticos |

## 2. Causas confirmadas nesta iteração

### 2.1 Logger com formatos literais

Antes, `VYGO_STAGE` reencaminhava `msg` crua para `vygo::vp::AndroidLog`, e essa função escrevia com formato `"%s"`. Assim, frases como `"... terminou (%d)"` apareciam sem expandir `%d`.

Correção:

- `runtime/vygo-editor.cpp`: `VYGOStagePrint(const char* fmt, ...)` faz `va_start`, `vsnprintf`, `va_end` e só depois chama `VYGOStageEmit`.
- O macro `VYGO_STAGE(msg, ...)` agora apenas encaminha para a função variável.

### 2.2 Erro de compilação detetado no primeiro commit da correção

A primeira versão do macro fazia `va_start` dentro de funções com argumentos fixos (`VygoEditorRun`, handlers de frames, etc.). O NDK/Clang reportou:

```text
error: 'va_start' used in function with fixed args
```

Isso fez falhar o run Android `50902286565` do commit `9d246a4`. Foi corrigido em `a8f2dd6`, movendo a lógica variável para `VYGOStagePrint`. O run seguinte (`50904047058`) compilou ambos os ABIs com sucesso.

### 2.3 Causa funcional ainda não fechada

O relatório do dispositivo indicava `VYGO_BOOT_005` seguido de `FALHA CRITICA: runtime.Initialize()`. No código, esse ramo é da plataforma SDL3, não de uma falha Vulkan. Contudo, sem a nova linha `SDL_GetError()` extraída do RMX3624, não é lícito afirmar se a causa foi:

- ausência/indisponibilidade do driver de vídeo SDL no processo;
- falha em criar a janela nativa antes da superfície Vulkan;
- incompatibilidade de flags da janela;
- outra falha iniciada antes do `vkCreateInstance`.

A instrumentação seguinte passa a capturar essa causa no próximo arranque físico.

## 3. Auditoria Vulkan 1.1 / extensões / features

### 3.1 Versão da instância

- Alvo principal: `VK_API_VERSION_1_1`.
- Fallback: `VK_API_VERSION_1_0` se a primeira criação falhar.
- Não são usadas nem pedidas `VK_API_VERSION_1_2` ou `VK_API_VERSION_1_3`.
- Não existem estruturas `VkPhysicalDeviceVulkan12Features`, `VkPhysicalDeviceVulkan13Features`, dynamic rendering, synchronization2 ou descriptor indexing obrigatórios.

### 3.2 Extensões de instância

- `VK_EXT_DEBUG_UTILS_EXTENSION_NAME` é usada apenas se existir e se a validação estiver ativada; nunca é obrigatória em release.
- As extensões necessárias à superfície vêm de `SDL_Vulkan_GetInstanceExtensions` e só são adicionadas após conferência na lista de extensões disponíveis; em falta, a falha é registada em vez de rebentar.

### 3.2 Dispositivo lógico

- Única extensão de dispositivo pedida: `VK_KHR_SWAPCHAIN_EXTENSION_NAME`, após `vkEnumerateDeviceExtensionProperties`.
- `VkPhysicalDeviceFeatures features{}` fica **zero**: nenhuma feature opcional de alta versão é ativada.
- É criada uma fila gráfica; a fila de apresentação é resolvida com fallback controlado.
- `volkLoadDevice(m_device)` só é chamado depois de `vkCreateDevice` devolver sucesso.

### 3.3 Swapchain e superfície

- Modo de apresentação: `VK_PRESENT_MODE_FIFO_KHR` é o garantido; `VK_PRESENT_MODE_MAILBOX_KHR` é apenas opcional quando vsync está desligado e disponível.
- Formato de depth usa cadeia de fallback: `D32_SFLOAT`, `D24_UNORM_S8_UINT`, `D32_SFLOAT_S8_UINT`, `D16_UNORM`.
- `vkCreateSwapchainKHR` agora regista `VkResult`, formato, extent e `presentMode`.
- O número de imagens do ImGui corresponde ao número real da swapchain.

### 3.4 ImGui

- `initInfo.ApiVersion = VK_API_VERSION_1_1`.
- O backend mantém o render pass clássico; não há substituição por OpenGL nem interface Java alternativa.
- `CheckVkResultFn` regista qualquer `VkResult` não sucesso do backend ImGui.
- Falha em `ImGui_ImplVulkan_Init` gera caixa de diagnóstico e `exit 4`, em vez de fecho silencioso.

## 4. Ficheiros modificados

| Ficheiro | Alteração principal |
|---|---|
| `runtime/vygo-editor.cpp` | Logger variável formatado; caixas `SDL_ShowSimpleMessageBox` nos exits 1–4; resumo dos diagnósticos; marcadores de falha detalhados. |
| `engine/VRuntime/Source/Runtime.cpp` | Checkpoints `RT-01`…`RT-07`; estado/notas Vulkan em cada ramo; erros de platform/render system no logcat. |
| `engine/VPlatform/Source/PlatformSDL3.cpp` | Logs de `SDL_Init`, `SDL_CreateWindow`, tamanho real e `SDL_Vulkan_CreateSurface`; `SDL_GetError()` em falhas. |
| `engine/VRenderer/Source/Renderer.cpp` | `volkInitialize`, instância 1.1→1.0, enumeração/seleção de GPU, extensão swapchain e `vkCreateDevice` com `VkResult`. |
| `engine/VRenderer/Source/RenderSystem.cpp` | Logs de superfície, família de apresentação, render pass, pipelines, swapchain, frame sync, primeiro frame e primeiro present; resultados numéricos nas falhas Vulkan. |
| `engine/VRenderer/Include/VRenderer/RenderSystem.hpp` | Estado interno para registar primeiro frame/presente. |
| `engine/VRenderer/Source/Swapchain.cpp` | `VkResult` e parâmetros relevantes em `vkCreateSwapchainKHR`. |
| `tools/diagnostic/python/vygodiag/logparse.py` | Reconhece `VkResult=-...`, falhas SDL de janela/superfície. |
| `tools/diagnostic/python/vygodiag/checkpoints.py` | `cp-first-frame` e `cp-first-present` passam a ter marcadores reais; fatalidade de janela SDL alargada. |
| `tools/diagnostic/tests/run_tests.py` | Regressão do logger/SDL/Vulkan; marcadores de primeiro frame/presente no fixture saudável. |
| `tools/diagnostic/tests/fixtures/runtime_platform_failure.txt` | Fixture sintético de `RT-02`/SDL/Vulkan. |
| `tools/diagnostic/tests/fixtures/healthy_boot.txt` | Evidência sintética `BOOT_011`/`BOOT_012`. |

Não foram modificados em 5B.6:

- `runtime/android/vygo_android_jni.cpp`
- `android/app/src/main/java/com/vygo/engine/MainActivity.java`

A assinatura preservada é:

```cpp
getExternalFilesDir -> "(Ljava/lang/String;)Ljava/io/File;"
getFilesDir         -> "()Ljava/io/File;"
```

## 5. Testes executados

### 5.1 Testes locais/estáticos

- Suíte da infraestrutura forense: **23 testes, OK; 1 skip opcional** (sem APK externo injetado no runner local).
- `git diff --check`: sem erros de whitespace.
- Auditoria local do APK final:
  - `arm64-v8a/libvygo-editor.so` e `x86_64/libvygo-editor.so` presentes;
  - `DT_NEEDED` inclui `liblog.so`, `libandroid.so`, `libdl.so`, `libvulkan.so`, `libEGL.so`, `libGLESv2.so`, `libc++_shared.so`;
  - símbolos `SDL_main` e `Java_com_vygo_engine_MainActivity_nativeSetProjectsTree` presentes;
  - strings com `VkResult=%d`, `SDL_GetError`, `BOOT_005`, `BOOT_007`, `BOOT_008`, `BOOT_011`, `BOOT_012` presentes.

### 5.2 CI Android

- `android` (`50905846313`): `assembleDebug` **success**; validação de APK **success**. O primeiro retry da sequência documental falhou por HTTP `429 Too Many Requests` ao descarregar dependências Maven; o retry do mesmo run passou e não indica erro de código.
- Validação CI confirma: ABIs `arm64-v8a` e `x86_64`, `DT_NEEDED`, símbolo `SDL_main`, símbolo JNI, atividade lançável `com.vygo.engine.MainActivity`, strings de diagnóstico.
- `android-diagnostic` (`50905846261`): gate estático `GATE_PASS`; veredito `STATIC_ONLY` por ausência de dispositivo/KVM de runtime.

### 5.3 Testes NÃO executados (pendentes de dispositivo físico)

Os seguintes itens do 5B.4 permaneceram `SKIPPED` e não podem ser considerados aprovados:

- 5 arranques a frio;
- 5 reinícios;
- pausa/retomada;
- mudança de orientação;
- perda/recuperação de foco;
- pressão de memória;
- inicialização sem e com projetos existentes;
- captura real de `logcat`, tombstones e estado do processo;
- confirmação de `RT-03`, `RT-04b DeviceReady`, `BOOT_007`, `BOOT_008`, `BOOT_010`, `BOOT_012`, `BOOT_011` no RMX3624;
- primeiro frame visível/screenshot não vazio;
- ausência de SIGABRT/SIGSEGV/JNI DETECTED ERROR durante os testes físicos.

O workflow `build` (`50905846346`) continua vermelho pelos fallos desktop já conhecidos: `scene_script` SegFault/heap-use-after-free em sanitizers, falhas de assets em ASan e Windows `0xc0000409`. Esses fallos não substituem nem validam o runtime Android.

## 6. Procedimento de validação física obrigatória

Com o Realme RMX3624 ligado por USB, com depuração autorizada:

```bash
cd vygo
export ANDROID_HOME=/caminho/Android/Sdk
./tools/diagnostic/vygo-android-diagnostic doctor
./tools/diagnostic/vygo-android-diagnostic all \
  --mode physical \
  --apk /caminho/app-debug.apk \
  --repeat 5 \
  --wait 15
```

Critérios físicos mínimos para declarar conclusão:

1. Ausência de `JNI DETECTED ERROR`, `NoSuchMethodError`, SIGABRT e SIGSEGV no arranque.
2. Presença de `RT-03 plataforma pronta`.
3. Se o dispositivo suportar Vulkan: presença de `RT-04b Vulkan device pronto` e `BOOT_007`.
4. Presença de `BOOT_008 ImGui Vulkan pronto`.
5. Presença de `BOOT_010`, `BOOT_012` e `BOOT_011`.
6. Processo vivo após 5 arranques a frio e 5 reinícios.
7. Pausa/retomada e mudança de orientação sem crash.
8. Relatório forense com `verdict` não negativo e os ficheiros exigidos pelo marco 5B.4.

Se o dispositivo falhar em `RT-02`, o primeiro artefacto a analisar é a linha `SDL_CreateWindow falhou: SDL_GetError="..."`; se falhar em Vulkan, a ordem é `volkInitialize`, `vkCreateInstance`, `vkEnumeratePhysicalDevices`, `vkCreateDevice` e `vkCreateSwapchainKHR`, cada uma com o seu `VkResult`.

## 7. Commits da iteração

| Commit | Função |
|---|---|
| `9d246a4e886eaa24eb35b8e360eb247b5c714deb` | Instrumentação Runtime/Vulkan/logger e suíte de diagnóstico. |
| `a8f2dd65a003daf8a9439676f3151dc30855cd1b` | Corrige `va_start` movedo o formato para função variável. |
| `a37f33a8005a5cd6c552124aab95dcad0b4095fe` | Remove warnings novos de formato/extensão Vulkan. |

## 8. Conclusão parcial

O APK debug Android foi reconstruído no CI e passou os gates de compilação, símbolos, ABIs, `DT_NEEDED` e strings de diagnóstico. A arquitetura continuou C++20/SDL3/Vulkan/Dear ImGui/Lua 5.4; não foi introduzido OpenGL, UI Java alternativa nem JNI desnecessário.

Ainda não é lícito declarar a app “resolvida no dispositivo”: falta a execução física no RMX3624. A nova instrumentação está pronta para transformar o próximo `logcat` na causa exata (SDL ou Vulkan), em vez do fecho silencioso atual.
