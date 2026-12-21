# Relatório Marco 5B.5 — Correção forense do crash JNI no arranque Android

**Data:** 2026-12-21
**Commit da correção:** `0eaa0a5`
**Dispositivo do relatório original:** realme RMX3624, Android 13 (ARM64)
Âmbito: corrigir `java.lang.NoSuchMethodError` em `AndroidFilesDir()` antes
de qualquer nova distribuição de APK; auditar toda a ponte JNI; preservar a
arquitetura C++20 / SDL3 / Vulkan / Dear ImGui / Lua 5.4.

---

## 1. Resumo executivo

O aplicativo abortava imediatamente no arranque com **SIGABRT**, dentro de
`AndroidFilesDir()` chamado por `SDL_main`. O tombstone reportado pelo
dispositivo mostrava:

```
JNI DETECTED ERROR IN APPLICATION
java.lang.NoSuchMethodError: no non-static method
"Lcom/vygo/engine/MainActivity;.getExternalFilesDir()Ljava/io/File;"
backtrace:
  AndroidFilesDir()
  SDL_main
  Java_org_libsdl_app_SDLActivity_nativeRunMain
signal: SIGABRT
```

**Causa raiz:** `GetMethodID` procurava `getExternalFilesDir` com a assinatura
`()Ljava/io/File;` (sem argumento). A API real de `Context` é

```java
public File getExternalFilesDir(@Nullable String type)
```

ou seja, a assinatura JNI correta é `(Ljava/lang/String;)Ljava/io/File;`.
A assinatura `()Ljava/io/File;` pertence a `Context.getFilesDir()`.
`GetMethodID` falha lançando `NoSuchMethodError`; como a exceência Java não
era limpa, a JNI abortava o processo na chamada seguinte (`JNI DETECTED
ERROR IN APPLICATION` → SIGABRT), antes de o `Runtime::Initialize` ser
alcançado.

**Correção:** assinatura correta com argumento `NULL` (raiz externa privada
da app, sem permissões); `getFilesDir()` mantido como fallback interno;
`ExceptionCheck()`/`ExceptionClear()` após cada operação JNI suscetível;
refs locais removidas; classe `MainActivity` em global ref cacheada;
`pickProjectsFolder()` passou a executar na UI thread no lado Java.

**Estado:** código corrigido e CI Android verde; a validação em dispositivo
físico permanece **pendente** (sem KVM/dispositivo neste ambiente) e está
descrita na secção 7. Compilação e CI não substituem a prova em device.

---

## 2. Evidência e cadeia causal

| Passo | Evidência | Consequência |
|---|---|---|
| 1 | `System.loadLibrary("vygo-editor")` concluiu (5B.3 corrigiu `DT_NEEDED`) | a `.so` carrega; já não há `UnsatisfiedLinkError` |
| 2 | `SDLActivity.nativeRunMain` resolve `SDL_main` e chama-o | entra em `runtime/vygo-editor.cpp` (Android `main`) |
| 3 | `SDL_main` chama `vygo::vp::AndroidFilesDir()` (linha ~621) | antes de `VygoEditorRun` / `Runtime::Initialize` |
| 4 | `GetMethodID(..., "getExternalFilesDir", "()Ljava/io/File;")` | ART lança `NoSuchMethodError` (método não existe com essa assinatura) |
| 5 | exceção pendente não limpa; continuação de chamadas JNI | `JNI DETECTED ERROR IN APPLICATION` → SIGABRT |
| 6 | processo encerra antes de `VYGO_BOOT_005`, Vulkan, ImGui ou primeiro frame | ecrã preto/fecho imediato relatado pelo utilizador |

Nota: `getExternalFilesDir(null)` devolve `/storage/emulated/0/Android/data/
com.vygo.engine/files` (armazenamento externo privado, sem permissões
`READ_EXTERNAL_STORAGE`); `getFilesDir()` devolve `/data/user/0/
com.vygo.engine/files` (interno privado); ambos são graváveis e a cascata
termina em `/data/data/com.vygo.engine/files` como último recurso.

---

## 3. Ficheiros modificados

| Ficheiro | Alteração |
|---|---|
| `runtime/android/vygo_android_jni.cpp` | Reescrita auditada: assinatura correta de `getExternalFilesDir`; fallback `getFilesDir`; `ExceptionCheck`/`ExceptionClear` em todas as chamadas suscetíveis; cache global da classe e dos `MethodID`; remoção de refs locais; validação de `NewStringUTF`; `nativeSetProjectsTree` robusto a `utf == NULL`. |
| `android/app/src/main/java/com/vygo/engine/MainActivity.java` | `pickProjectsFolder()` passa a usar `runOnUiThread(...)`; `startActivityForResult` não pode ser chamado no thread SDL. Nenhum novo método nativo nem UI Java. |
| `tools/diagnostic/python/vygodiag/logparse.py` | Categoria `jni_error` reconhece `NoSuchMethodError`, `NoSuchFieldError`, `no non-static method`. |
| `tools/diagnostic/python/vygodiag/checkpoints.py` | `cp-jni-init` e `cp-filesystem` reconhecem o fatal `NoSuchMethodError`; evidências positivas dos logs de resolução da pasta. |
| `tools/diagnostic/tests/run_tests.py` | 9 testes novos: regressão do tombstone (parser + checkpoints) e auditoria estática da fonte JNI. |
| `tools/diagnostic/tests/fixtures/crash_jni_no_method.txt` | Fixture sintético de regressão do cenário `NoSuchMethodError`/SIGABRT. |
| `docs/RELATORIO_JNI_5B5.md` | Este relatório. |
| `docs/ROADMAP.md` | Nota de estado do marco 5B.5. |

Ficheiros **não** modificados: `engine/`, `runtime/vygo-editor.cpp` (contrato
de chamada mantido), `SDL3`, backend Vulkan, backend ImGui, Lua, manifesto e
`build.gradle`.

---

## 4. Correção técnica

### 4.1 Resolução da pasta de ficheiros

Ordem nova em `AndroidFilesDir()`:

1. `Context.getExternalFilesDir(NULL)` — assinatura
   `(Ljava/lang/String;)Ljava/io/File;`; `NULL` representa `String type = null`
   (raiz do external-files privado).
2. `Context.getFilesDir()` — assinatura `()Ljava/io/File;` (interno privado).
3. Fallback direto `/data/data/com.vygo.engine/files`, criado com
   `std::filesystem::create_directories`; `EnsureWritableDir()` verifica
   existência e gravabilidade antes de aceitar o caminho.

Cada chamada valida `ExceptionCheck()`; em caso de exceção, `ExceptionClear()`
e passagem para o fallback seguinte — nunca se prossegue JNI com exceção
pendente.

### 4.2 Higiene JNI

- Classe `com/vygo/engine/MainActivity` resolvida primeiro via
  `GetObjectClass(activity)` (objeto real, sem depender do classloader do
  thread nativo) e guardada em **global ref**; `FindClass` é último recurso.
- `MethodID` de cada método cacheado após a primeira resolução.
- Todas as refs locais (`jclass`, `jstring`, `jobject` resultantes) são
  removidas com `DeleteLocalRef` no fim do uso.
- `NewStringUTF` retorno nulo (OOM) é tratado antes da chamada.
- `GetStringUTFChars`/`ReleaseStringUTFChars` só pareados quando `utf != NULL`.

### 4.3 Thread SAF

`AndroidPickProjectsFolder()` continua a expor a mesma função nativa
`void`; a mudança está no Java: `runOnUiThread(() -> startActivityForResult(...))`,
cumprindo o requisito de não introduzir interface Java alternativa.

---

## 5. Auditoria JNI completa (todas as superfícies nativas)

| Ponte nativa | Método Java | Assinatura JNI correta | Situação antes | Depois |
|---|---|---|---|---|
| `AndroidFilesDir` → externo | `Context.getExternalFilesDir(String)` | `(Ljava/lang/String;)Ljava/io/File;` | **errada:** `()Ljava/io/File;` → `NoSuchMethodError` | corrigida; argumento `NULL`; exceção limpa |
| `AndroidFilesDir` → interno | `Context.getFilesDir()` | `()Ljava/io/File;` | assinatura correta, sem `ExceptionCheck` | mantida; higiene adicionada |
| `JniFilePath` | `java.io.File.getPath()` | `()Ljava/lang/String;` | sem limpeza de exceção; refs por verificar | `ExceptionCheck/Clear`; refs removidas |
| `AndroidSavedTree` | `MainActivity.getSavedProjectsTree()` | `()Ljava/lang/String;` | `FindClass` por chamada; sem clear após `GetMethodID`/call | global ref + MethodID cache; clear; ref delete |
| `AndroidPickProjectsFolder` | `MainActivity.pickProjectsFolder()` | `()V` | só limpava após call; Java chamava `startActivityForResult` no thread nativo | cache + clear; Java `runOnUiThread` |
| `AndroidSafWrite` | `MainActivity.safWrite(String,String)` | `(Ljava/lang/String;Ljava/lang/String;)Z` | sem clear após `GetMethodID`; `NewStringUTF` sem nulo | `ResolveMethod` com clear; nulo tratado; refs limpas |
| `AndroidSafRead` | `MainActivity.safRead(String)` | `(Ljava/lang/String;)Ljava/lang/String;` | exceção limpa mas ordem de refs melhorável; `FindClass` por chamada | cache; clear antes de usar resultado; refs limpas |
| `nativeSetProjectsTree(String)` | export JNI `Java_com_vygo_engine_MainActivity_nativeSetProjectsTree` | `(Ljava/lang/String;)V` | `ReleaseStringUTFChars` sem guarda de `NULL` | guarda adicionada; sem chamadas adicionais |

**Ausências verificadas (audit negativo):**

- `GetStaticMethodID`: 0 ocorrências (não há chamadas a métodos estáticos
  próprios; os métodos estáticos da SDLActivity são geridos pela SDL3).
- `GetFieldID` / `GetStaticFieldID`: 0 ocorrências.
- Não há campos Java acedidos por JNI.
- `runtime/android/vygo_android_main.cpp` não está incluído em nenhum alvo
  do `runtime/CMakeLists.txt` (código morto histórico; não exporta símbolos).
- Os métodos herdados de `Activity`/`Context` (`getExternalFilesDir`,
  `getFilesDir`) são resolvíveis sobre o objeto `Context` devolvido por
  `SDL_GetAndroidActivity()` (`SDLActivity.getContext()`), sem necessidade de
  chamar métodos estáticos.

### Compatibilidade dos métodos Java (verificado em `MainActivity.java`)

| Método | Modificador | Assinatura Java | Assinatura JNI |
|---|---|---|---|
| `pickProjectsFolder()` | `public` | `void` | `()V` |
| `getSavedProjectsTree()` | `public` | `String` | `()Ljava/lang/String;` |
| `safWrite(String, String)` | `public` | `boolean` | `(Ljava/lang/String;Ljava/lang/String;)Z` |
| `safRead(String)` | `public` | `String` | `(Ljava/lang/String;)Ljava/lang/String;` |
| `nativeSetProjectsTree(String)` | `protected native` | `void` | `(Ljava/lang/String;)V` |

---

## 6. Testes e evidências

### 6.1 Executados neste ambiente (estáticos e de suite)

| Evidência | Resultado |
|---|---|
| Compilação sintática do TU JNI (`g++ -std=c++20 -fsyntax-only` com headers stub de JNI/log, includes reais de SDL3 e VPlatform) | **OK**, sem erros |
| Suite de diagnóstico `tools/diagnostic/tests/run_tests.py` | **20 testes, 19 OK, 1 SKIPPED** (gate real de APK só com `VYGO_TEST_APK`); 9 testes novos deste marco |
| Testes novos de regressão do tombstone | `jni_error`, `fatal_exception`, `native_signal` categorizados; `cp-jni-init` e `cp-filesystem` FAIL no fixture; `cp-runtime-init` nunca PASS |
| Auditoria estática da fonte | `(Ljava/lang/String;)Ljava/io/File;` presente; associação errada `"getExternalFilesDir", "()Ljava/io/File;"` ausente; `ExceptionCheck`/`ExceptionClear` presentes; `DeleteLocalRef` ≥ 10 |
| CI `android` (run `50870328859`) | **success** — `assembleDebug` arm64-v8a + x86_64; `DT_NEEDED` completo; `T SDL_main`; símbolo JNI exportado; activity lançável |
| CI `android-diagnostic` (run `50870328798`) | **success**; gate offline **GATE_PASS** nos dois ABIs; veredicto `STATIC_ONLY`; 13 testes de runtime `SKIPPED` (sem KVM/dispositivo) |
| CI `build` (run `50870328766`) | **failure pré-existente** e não relacionado: Linux `scene_script` SEGFAULT nos testes desktop; Windows `Testes` (assets `0xc0000409`); sanitizers. Já falhavam antes de 5B.3/5B.4/5B.5. |

### 6.2 Critérios do pedido (secção 4 — testes antes do APK)

| Critério | Estado nesta sessão | Prova em falta |
|---|---|---|
| Resolução de `getExternalFilesDir` testada | Assinatura corrigida e auditada estaticamente; fixture de regressão a validar parser | Chamada real no device |
| `getFilesDir` testado | Fallback mantido com assinatura `()Ljava/io/File;` | Chamada real no device |
| Diretório existe e é gravável | `EnsureWritableDir` cria/verifica em código | `ls -ld`/`touch` no device via ADB |
| `SDL_main` ultrapassa `AndroidFilesDir()` | Causa do abort removida no código; CI compila | Logcat com `pasta de ficheiros:` e ausência de SIGABRT |
| `Runtime::Initialize` alcançado | Não alterado; contrato da chamada preservado | `VYGO_BOOT_005` no logcat |
| Arranque Vulkan prossegue | Não alterado | `VYGO_BOOT_007` / ausência de `VK_ERROR_*` |
| ImGui inicializa | Não alterado | `VYGO_BOOT_008` |
| Primeiro frame apresentado | Não alterado | Screenshot não vazio + `VYGO_BOOT_010` |
| Regressão com bugreport/tombstone original | Fixture sintético reproduz o padrão do tombstone transcrito; o ficheiro original não foi disponibilizado neste VM | Recolher `/data/tombstones/*` e `bugreport.zip` no device e arquivar num run físico |

### 6.3 Prova de funcionamento (secção 5 do pedido) — pendente

Este VM não tem `/dev/kvm`, apenas 2 vCPU e ~3.9 GiB RAM, e não há telefone
conectado por ADB. Os 5 arranques a frio, 5 reinícios, pausa/retoma, captura
de tombstones e verificação do primeiro frame só podem ser executados num
device real ou runner com KVM; a infraestrutura 5B.4 já suporta esse modo.
Nenhum resultado de runtime foi inventado.

---

## 7. Procedimento de validação física (quando o realme estiver conectado)

```bash
# 1. Liga depuração USB no realme RMX3624 e autoriza este computador
adb devices   # deve listar o aparelho; ANDROID_SERIAL opcional

# 2. Sequência completa de diagnóstico (5 cold starts, 5 restarts,
#    pausa/retoma, logcat completo, tombstones, processo e primeiro frame)
./tools/diagnostic/vygo-android-diagnostic all --mode physical \
    --apk android/app/build/outputs/apk/debug/app-debug.apk --repeat 5
```

Critérios de sucesso (secção 6 do pedido):

- [ ] Ausência total de `NoSuchMethodError` e `JNI DETECTED ERROR`.
- [ ] Ausência de SIGABRT/SIGSEGV durante o arranque.
- [ ] `VYGO_BOOT_001`, `pasta de ficheiros: ...`, `VYGO_BOOT_005`.
- [ ] Vulkan inicializado (`VYGO_BOOT_007`, sem `VK_ERROR_*`).
- [ ] ImGui inicializado (`VYGO_BOOT_008`).
- [ ] `VYGO_BOOT_010` e primeiro frame apresentado (screenshot não vazio).
- [ ] Processo sobrevive a 5 cold starts, 5 reinícios e pausa/retoma.
- [ ] `test_results.json` sem falhas; `forensic_report.md` sem primeiros erros.

---

## 8. Limitações declaradas

1. **Sem prova de runtime neste ambiente:** o APK gerado na CI é um gate de
   compilação/estático; não substitui validação em dispositivo.
2. **Tombstone original ausente como ficheiro:** a correção parte da
   transcrição fornecida; o padrão exato foi codificado no fixture sintético.
3. **`build.yml` continua vermelho** por falhas desktop anteriores a este
   marco (não conflitar com o arranque Android).
4. Itens conhecidos transportados de marcos anteriores e não alterados agora:
   mapeamento de `fingerID` tátil, tratamento fino de perda de superfície,
   teclado numérico sobre superfície, `vygo_android_main.cpp` (morto).
5. A app continua a não ter assinatura release (credenciais externas).

## 9. Preservação arquitetural (regras inegociáveis)

- Mantido C++20, SDL3, Vulkan, Dear ImGui e Lua 5.4.
- Nenhum fallback OpenGL; nenhuma interface Java substituta; nenhum JNI
  usado como UI; nenhuma funcionalidade removida para esconder erro.
- A ponte JNI limitou-se a corrigir assinaturas, exceções e ciclo de thread;
  não toca em renderer, pipeline de assets ou scripting.

## 10. Referências de execução

- Correção de código: commit `0eaa0a5`; documentação: commit `83e54b5`
  (ambos pushed em `main`).
- CI Android no commit da correção: run `50870328859` — success.
- CI Diagnóstico no commit da correção: run `50870328798` — success.
- CI Android em HEAD `83e54b5`: run `50872563179` — success
  (https://github.com/criandojogodenovo-sketch/vygo/actions/runs/50872563179).
- CI Diagnóstico em HEAD `83e54b5`: run `50872563080` — success
  (https://github.com/criandojogodenovo-sketch/vygo/actions/runs/50872563080);
  gate `GATE_PASS`, veredicto `STATIC_ONLY`, 13 testes de runtime SKIPPED
  honestamente (sem device/KVM).
- CI build (falha pré-existente, fora de escopo): runs `50870328766`,
  `50872563337` e `50873702880` — `scene_script` SEGFAULT (Linux) e `Testes`
  (Windows assets); não relacionados com a ponte JNI.
- **HEAD final `275ce38`:** android `50873702775` success;
  android-diagnostic `50873702803` success; build `50873702880` failure
  pré-existente.
- Suite offline do HEAD: `5B5-evidence/head_offline/`
  (`verdict.json`: `STATIC_ONLY`; `apk_gate.json`: `GATE_PASS`;
  SHA256 do APK do artefacto CI `31138c62e55f...`; 16 620 211 bytes).
- O APK dos artefactos CI existe apenas como gate de compilação/estático;
  não foi distribuído como APK de release antes da validação física.
