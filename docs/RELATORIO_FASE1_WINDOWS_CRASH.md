# RELATÓRIO — Crash 0xC0000409 na suite `assets` (Windows/MSVC), causa-raiz e correcção

FASE1/F2 · 2026-12-23 · branch `fix/windows-assets-crash-diag` · PR #3

## 1. Sintoma e historial

Desde antes do M6 que o job Windows (MSVC) da CI crasha na suite `assets`
com `Exit code 0xc0000409` **sem qualquer output**, e 13+ runs falharam
assim. Diagnósticos anteriores:

- b405c4f: guard por-teste nos 2 testes Vulkan → **continuou a crashar**
  (prova de que não eram esses testes).
- 903925e: suite inteira guardada no MSVC como NOT TESTED (honesto, mas o
  bloqueio mantinha-se; regra 5: não avançar fases com bloqueios activos).

Hipóteses anteriores ("CRT init/globals com runtime Vulkan WARP",
"crash no arranque antes de qualquer teste") **não tinham evidência** —
o run b405c4f mostrou 1,03s de execução real e output zero, e output
zero NÃO prova "antes de main" quando a stream pode estar bufferizada.

## 2. Evidência recolhida (PR #3, run 51305394589, job Windows)

Instrumentação do branch de diagnóstico (tudo MSVC-only; Linux/Android
inalterados):

- `vtest.hpp`: stdout `_IONBF`, `std::set_terminate` que imprime antes do
  abort, try/catch por teste (MSVC).
- `tests/CMakeLists.txt`: `/Zi /DEBUG /MAP` no `vygo_test_assets`.
- CI Windows: **WER LocalDumps** (dump completo do crash), execução
  directa sem ctest, artefacto `windows-crash-diag` (dump+map+pdb+log).

Resultado: o crash reproduziu (`EXITCODE=-1073740791` = 0xC0000409) e o
dump WER foi escrito. Análise do dump (minidump + map + desmontagem):

1. Excepção: código 0xC0000409, `ExceptionInformation[0] = 5` =
   `FAST_FAIL_FATAL_APP_EXIT` (o fail-fast do `abort()`/`_invoke_watson`
   no UCRT). RIP = `ucrtbase!_invoke_watson+0x18` = `int 29h` (ecx=5).
2. Stack viva (unwind por `.pdata` de cada módulo):
   `RtlUserThreadStart → BaseThreadInitThunk → __scrt_common_main_seh
   → main+0x25 → setvbuf (ucrtbase) → … → _invoke_watson → int 29h`.
   **`main+0x25` é o endereço de retorno da 1ª chamada de `main`** —
   `setvbuf(stdout, NULL, _IOLBF, 0)` — antes de qualquer `printf`
   (por isso output zero; não era crash "no arranque" nem nos estáticos).
3. Desmontagem de `setvbuf` (ucrtbase+0x61BB0): com `_IOLBF`, a
   validação exige `size >= 2` (`lea rax,[r9-2]; cmp rax,0x7ffffffd;
   jbe` — não tomado com size=0) → caminho de parâmetro inválido:
   `mov dword [rax+0x2c], 0x16` (**EINVAL**) e `call` ao mecanismo de
   parâmetro-inválido (retorno = `setvbuf+0xCC`, também na stack viva) →
   `_invoke_watson` → `IsProcessorFeaturePresent(PF_FASTFAIL_AVAILABLE
   =0x17)` → TRUE → `__fastfail(5)`.
4. `setvbuf(stdout, NULL, _IOLBF, 0)` existe **apenas** em
   `tests/test_assets.cpp` (introduzida no commit 600226b, "output
   line-buffered") — por isso só esta suite crashava no Windows.
5. O glibc aceita `setvbuf(_IOLBF, size=0)` sem erro — Linux/ASan
   passavam 12/12 sempre (validação local: 13/13 suites, 12/12 na assets).

## 3. Causa-raiz

`setvbuf(stdout, nullptr, _IOLBF, 0)` é uma **chamada inválida no UCRT**:
com `_IOLBF`/`_IOFBF` e buffer NULL, o `size` tem de ser ≥ 2. Em Release,
o parâmetro inválido dispara `_invoke_watson` → `__fastfail(
FAST_FAIL_FATAL_APP_EXIT)` → exit `0xC0000409` **na primeira linha de
`main`**, antes de qualquer output. Os guards por-teste e por-suite nunca
podiam apanhá-lo porque o crash é anterior aos testes.

## 4. Correcção

- `tests/test_assets.cpp`: `setvbuf(stdout, nullptr, _IONBF, 0)`.
  `_IONBF` ignora `size` (válido no UCRT e no glibc) e cumpre MELHOR o
  objectivo original do 600226b: sem buffer, o output sobrevive a
  qualquer crash (o fail-fast mata sem flush, logo nada pode ficar
  retido na stream).
- Guards MSVC da suite e dos 2 testes Vulkan **removidos** — a suite
  volta a correr as 12 provas no Windows.
- Mantém-se (permanente, MSVC-only, regra 4): stdout sem buffer em
  `RunAll`, `set_terminate` que imprime antes do abort, try/catch por
  teste, `/MAP`+PDB do executável, WER LocalDumps + artefacto na CI —
  qualquer crash futuro no Windows produz output até ao sítio exacto e
  dump simbolizável.

## 5. Testes e resultados

| Plataforma | Antes | Depois |
|---|---|---|
| Linux (gcc, local, sem Vulkan ICD) | 13/13 suites PASS (2.08s) | 13/13 PASS (build+ctest re-validados) |
| Linux (CI gcc + lavapipe) | PASS | ver run do fix (PR #3) |
| Linux ASan/UBSan (CI) | PASS | ver run do fix (PR #3) |
| Windows (MSVC, CI) | assets: FAIL 0xC0000409 (10+ runs) | ver run do fix (PR #3) |
| Android (CI apk+gates) | PASS (CI; device real NOT TESTED) | ver run do fix (PR #3) |

Limitação conhecida: os 2 testes Vulkan da suite (`scene_renders_…`,
`light_changes_…`) saltam com "[skip] sem driver Vulkan" quando não há
ICD — o resumo "N/N passaram" conta-os como passados; o salto está
impresso no log (NOT TESTED visível). Contabilização formal de skips no
framework fica como trabalho futuro (mínima invasão agora, regra 5).

## 6. Ficheiros alterados

- `tests/test_assets.cpp` — causa-raiz corrigida; guards removidos.
- `tests/vtest.hpp` — stdout sem buffer + terminate + try/catch (MSVC).
- `tests/CMakeLists.txt` — `/Zi /DEBUG /MAP` no exe de testes (MSVC).
- `.github/workflows/build.yml` — WER LocalDumps, execução directa,
  artefacto `windows-crash-diag`, texto do relatório Windows.
